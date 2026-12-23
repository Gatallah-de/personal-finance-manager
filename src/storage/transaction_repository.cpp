#include <finance/core/text.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <string>
#include <variant>

namespace finance::storage {

namespace {

constexpr std::string_view kColumns =
    "id, account_id, booking_date, value_date, amount_cents, payee, purpose, "
    "counterparty_iban, notes, category_id, category_source, bank_category, booking_text, "
    "import_batch_id, fingerprint, rule_id";

core::Date read_date(const std::string& text) {
    const auto date = core::parse_iso_date(text);
    if (!date) {
        throw DatabaseError("invalid date in database: " + text, 0);
    }
    return *date;
}

core::Transaction read_transaction(const Statement& row) {
    core::Transaction t;
    t.id = row.column_int64(0);
    t.account_id = row.column_int64(1);
    t.booking_date = read_date(row.column_text(2));
    if (const auto value_date = row.column_optional_text(3)) {
        t.value_date = read_date(*value_date);
    }
    t.amount = core::Money::from_cents(row.column_int64(4));
    t.payee = row.column_text(5);
    t.purpose = row.column_text(6);
    t.counterparty_iban = row.column_text(7);
    t.notes = row.column_text(8);
    t.category_id = row.column_optional_int64(9);
    const auto source = core::parse_category_source(row.column_text(10));
    if (!source) {
        throw DatabaseError("invalid category source in database: " + row.column_text(10), 0);
    }
    t.category_source = *source;
    t.bank_category = row.column_text(11);
    t.booking_text = row.column_text(12);
    t.import_batch_id = row.column_optional_int64(13);
    t.fingerprint = row.column_optional_text(14);
    t.rule_id = row.column_optional_int64(15);
    return t;
}

std::optional<std::string> optional_date(const std::optional<core::Date>& date) {
    if (!date) {
        return std::nullopt;
    }
    return core::format_iso_date(*date);
}

// Binds the 15 data columns (everything except id) starting at parameter 1.
void bind_fields(Statement& statement, const core::Transaction& t) {
    statement.bind(1, t.account_id)
        .bind(2, core::format_iso_date(t.booking_date))
        .bind(3, optional_date(t.value_date))
        .bind(4, t.amount.cents())
        .bind(5, t.payee)
        .bind(6, t.purpose)
        .bind(7, t.counterparty_iban)
        .bind(8, t.notes)
        .bind(9, t.category_id)
        .bind(10, core::to_string(t.category_source))
        .bind(11, t.bank_category)
        .bind(12, t.booking_text)
        .bind(13, t.import_batch_id)
        .bind(14, t.fingerprint)
        .bind(15, t.rule_id);
}

} // namespace

core::Id TransactionRepository::insert(const core::Transaction& transaction) {
    auto statement = db_.prepare(R"sql(
        INSERT INTO transactions (account_id, booking_date, value_date, amount_cents, payee,
                                  purpose, counterparty_iban, notes, category_id,
                                  category_source, bank_category, booking_text,
                                  import_batch_id, fingerprint, rule_id)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?))sql");
    bind_fields(statement, transaction);
    statement.run();
    return db_.last_insert_rowid();
}

void TransactionRepository::update(const core::Transaction& transaction) {
    auto statement = db_.prepare(R"sql(
        UPDATE transactions
           SET account_id = ?, booking_date = ?, value_date = ?, amount_cents = ?, payee = ?,
               purpose = ?, counterparty_iban = ?, notes = ?, category_id = ?,
               category_source = ?, bank_category = ?, booking_text = ?,
               import_batch_id = ?, fingerprint = ?, rule_id = ?,
               updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now')
         WHERE id = ?)sql");
    bind_fields(statement, transaction);
    statement.bind(16, transaction.id);
    statement.run();
}

void TransactionRepository::set_category(core::Id id, std::optional<core::Id> category_id,
                                         core::CategorySource source,
                                         std::optional<core::Id> rule_id) {
    db_.prepare("UPDATE transactions SET category_id = ?, category_source = ?, rule_id = ? "
                "WHERE id = ?")
        .bind(1, category_id)
        .bind(2, core::to_string(source))
        .bind(3, rule_id)
        .bind(4, id)
        .run();
}

void TransactionRepository::remove(core::Id id) {
    db_.prepare("DELETE FROM transactions WHERE id = ?").bind(1, id).run();
}

std::optional<core::Transaction> TransactionRepository::find(core::Id id) {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM transactions WHERE id = ?");
    statement.bind(1, id);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_transaction(statement);
}

std::vector<core::Transaction> TransactionRepository::query(const TransactionFilter& filter) {
    std::string sql = "SELECT " + std::string(kColumns) + " FROM transactions WHERE 1 = 1";
    std::vector<std::variant<std::int64_t, std::string>> params;

    if (filter.account_id) {
        sql += " AND account_id = ?";
        params.emplace_back(*filter.account_id);
    }
    if (filter.uncategorized_only) {
        sql += " AND category_id IS NULL";
    } else if (filter.category_id) {
        sql += " AND category_id = ?";
        params.emplace_back(*filter.category_id);
    }
    if (filter.from) {
        sql += " AND booking_date >= ?";
        params.emplace_back(core::format_iso_date(*filter.from));
    }
    if (filter.to) {
        sql += " AND booking_date <= ?";
        params.emplace_back(core::format_iso_date(*filter.to));
    }
    if (filter.min_amount) {
        sql += " AND amount_cents >= ?";
        params.emplace_back(filter.min_amount->cents());
    }
    if (filter.max_amount) {
        sql += " AND amount_cents <= ?";
        params.emplace_back(filter.max_amount->cents());
    }
    if (const std::string match = to_fts5_query(filter.search); !match.empty()) {
        sql += " AND id IN (SELECT rowid FROM transactions_fts WHERE transactions_fts MATCH ?)";
        params.emplace_back(match);
    }
    sql += " ORDER BY booking_date DESC, id DESC";
    if (filter.limit > 0) {
        sql += " LIMIT ?";
        params.emplace_back(static_cast<std::int64_t>(filter.limit));
    }

    auto statement = db_.prepare(sql);
    int index = 1;
    for (const auto& param : params) {
        std::visit([&](const auto& value) { statement.bind(index++, value); }, param);
    }
    std::vector<core::Transaction> result;
    while (statement.step()) {
        result.push_back(read_transaction(statement));
    }
    return result;
}

std::string to_fts5_query(std::string_view text) {
    std::string query;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t') {
            ++i;
        }
        if (start == i) {
            break;
        }
        if (!query.empty()) {
            query += ' ';
        }
        query += '"';
        for (const char c : text.substr(start, i - start)) {
            if (c == '"') {
                query += '"'; // FTS5 escapes a quote inside a string by doubling it
            }
            query += c;
        }
        query += "\"*";
    }
    return query;
}

} // namespace finance::storage
