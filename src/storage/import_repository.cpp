#include <finance/core/text.hpp>
#include <finance/storage/import_repository.hpp>

namespace finance::storage {

namespace {

constexpr std::string_view kProfileColumns =
    "name, label, delimiter, quote, encoding, date_format, decimal_sep, thousands_sep, "
    "col_booking_date, col_value_date, col_amount, col_debit, col_credit, col_payee, "
    "col_payee_incoming, col_purpose, col_counterparty_iban, col_own_iban, col_bank_category, "
    "col_booking_text, col_status, pending_marker";

std::string char_text(char c) {
    return c == '\0' ? std::string() : std::string(1, c);
}
char text_char(const std::string& s) {
    return s.empty() ? '\0' : s.front();
}

core::ImportProfile read_profile(const Statement& row) {
    core::ImportProfile p;
    p.name = row.column_text(0);
    p.label = row.column_text(1);
    p.delimiter = text_char(row.column_text(2));
    p.quote = text_char(row.column_text(3));
    p.encoding = core::parse_encoding(row.column_text(4)).value_or(core::Encoding::Auto);
    p.date_format = row.column_text(5);
    p.numbers = {text_char(row.column_text(6)), text_char(row.column_text(7))};
    p.booking_date = row.column_text(8);
    p.value_date = row.column_text(9);
    p.amount = row.column_text(10);
    p.debit = row.column_text(11);
    p.credit = row.column_text(12);
    p.payee = row.column_text(13);
    p.payee_incoming = row.column_text(14);
    p.purpose = row.column_text(15);
    p.counterparty_iban = row.column_text(16);
    p.own_iban = row.column_text(17);
    p.bank_category = row.column_text(18);
    p.booking_text = row.column_text(19);
    p.status = row.column_text(20);
    p.pending_marker = row.column_text(21);
    return p;
}

constexpr std::string_view kBatchColumns =
    "id, account_id, profile, file_name, file_sha256, imported_at, rows_total, rows_imported, "
    "rows_duplicate";

ImportBatch read_batch(const Statement& row) {
    return ImportBatch{row.column_int64(0), row.column_int64(1), row.column_text(2),
                       row.column_text(3),  row.column_text(4),  row.column_text(5),
                       row.column_int64(6), row.column_int64(7), row.column_int64(8)};
}

BankCategoryMapping read_mapping(const Statement& row) {
    return BankCategoryMapping{row.column_text(0), row.column_text(1), row.column_optional_int64(2),
                               row.column_int64(3) != 0};
}

} // namespace

// --- Profiles ---------------------------------------------------------------------------

void ImportRepository::insert_profile(const core::ImportProfile& p) {
    auto statement = db_.prepare("INSERT INTO import_profiles (" + std::string(kProfileColumns) +
                                 ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
                                 "?, ?, ?, ?, ?)");
    statement.bind(1, p.name)
        .bind(2, p.label)
        .bind(3, char_text(p.delimiter))
        .bind(4, char_text(p.quote))
        .bind(5, core::to_string(p.encoding))
        .bind(6, p.date_format)
        .bind(7, char_text(p.numbers.decimal))
        .bind(8, char_text(p.numbers.thousands))
        .bind(9, p.booking_date)
        .bind(10, p.value_date)
        .bind(11, p.amount)
        .bind(12, p.debit)
        .bind(13, p.credit)
        .bind(14, p.payee)
        .bind(15, p.payee_incoming)
        .bind(16, p.purpose)
        .bind(17, p.counterparty_iban)
        .bind(18, p.own_iban)
        .bind(19, p.bank_category)
        .bind(20, p.booking_text)
        .bind(21, p.status)
        .bind(22, p.pending_marker)
        .run();
}

void ImportRepository::remove_profile(std::string_view name) {
    db_.prepare("DELETE FROM import_profiles WHERE name = ?").bind(1, name).run();
}

std::optional<core::ImportProfile> ImportRepository::find_profile(std::string_view name) {
    auto statement = db_.prepare("SELECT " + std::string(kProfileColumns) +
                                 " FROM import_profiles WHERE name = ?");
    statement.bind(1, name);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_profile(statement);
}

std::vector<core::ImportProfile> ImportRepository::list_profiles() {
    auto statement = db_.prepare("SELECT " + std::string(kProfileColumns) +
                                 " FROM import_profiles ORDER BY name");
    std::vector<core::ImportProfile> profiles;
    while (statement.step()) {
        profiles.push_back(read_profile(statement));
    }
    return profiles;
}

// --- Batches ----------------------------------------------------------------------------

core::Id ImportRepository::insert_batch(const ImportBatch& batch) {
    db_.prepare("INSERT INTO import_batches (account_id, profile, file_name, file_sha256, "
                "rows_total, rows_imported, rows_duplicate) VALUES (?, ?, ?, ?, ?, ?, ?)")
        .bind(1, batch.account_id)
        .bind(2, batch.profile)
        .bind(3, batch.file_name)
        .bind(4, batch.file_sha256)
        .bind(5, batch.rows_total)
        .bind(6, batch.rows_imported)
        .bind(7, batch.rows_duplicate)
        .run();
    return db_.last_insert_rowid();
}

void ImportRepository::update_batch_counts(core::Id id, std::int64_t total, std::int64_t imported,
                                           std::int64_t duplicate) {
    db_.prepare("UPDATE import_batches SET rows_total = ?, rows_imported = ?, rows_duplicate = ? "
                "WHERE id = ?")
        .bind(1, total)
        .bind(2, imported)
        .bind(3, duplicate)
        .bind(4, id)
        .run();
}

void ImportRepository::remove_batch(core::Id id) {
    db_.prepare("DELETE FROM import_batches WHERE id = ?").bind(1, id).run();
}

std::optional<ImportBatch> ImportRepository::find_batch(core::Id id) {
    auto statement =
        db_.prepare("SELECT " + std::string(kBatchColumns) + " FROM import_batches WHERE id = ?");
    statement.bind(1, id);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_batch(statement);
}

std::vector<ImportBatch> ImportRepository::list_batches() {
    auto statement = db_.prepare("SELECT " + std::string(kBatchColumns) +
                                 " FROM import_batches ORDER BY id DESC");
    std::vector<ImportBatch> batches;
    while (statement.step()) {
        batches.push_back(read_batch(statement));
    }
    return batches;
}

std::optional<ImportBatch> ImportRepository::find_batch_by_file(core::Id account_id,
                                                                std::string_view sha256) {
    auto statement = db_.prepare("SELECT " + std::string(kBatchColumns) +
                                 " FROM import_batches WHERE account_id = ? AND file_sha256 = ? "
                                 "ORDER BY id DESC LIMIT 1");
    statement.bind(1, account_id).bind(2, sha256);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_batch(statement);
}

std::int64_t ImportRepository::count_in_batch(core::Id id) {
    auto statement = db_.prepare("SELECT COUNT(*) FROM transactions WHERE import_batch_id = ?");
    statement.bind(1, id);
    statement.step();
    return statement.column_int64(0);
}

std::int64_t ImportRepository::count_edited_in_batch(core::Id id) {
    auto statement =
        db_.prepare("SELECT COUNT(*) FROM transactions WHERE import_batch_id = ? "
                    "AND (updated_at > created_at OR category_source = 'manual' OR notes <> '')");
    statement.bind(1, id);
    statement.step();
    return statement.column_int64(0);
}

bool ImportRepository::fingerprint_exists(core::Id account_id, std::string_view fingerprint) {
    auto statement =
        db_.prepare("SELECT 1 FROM transactions WHERE account_id = ? AND fingerprint = ?");
    statement.bind(1, account_id).bind(2, fingerprint);
    return statement.step();
}

// --- Bank categories --------------------------------------------------------------------

std::map<std::string, BankCategoryMapping> ImportRepository::mappings(std::string_view profile) {
    auto statement = db_.prepare("SELECT profile, name, category_id, ignored FROM bank_categories "
                                 "WHERE profile = ?");
    statement.bind(1, profile);
    std::map<std::string, BankCategoryMapping> result;
    while (statement.step()) {
        auto mapping = read_mapping(statement);
        std::string key = core::fold_case(mapping.name);
        result.emplace(std::move(key), std::move(mapping));
    }
    return result;
}

std::vector<BankCategoryMapping> ImportRepository::list_mappings() {
    auto statement = db_.prepare("SELECT profile, name, category_id, ignored FROM bank_categories "
                                 "ORDER BY profile, name");
    std::vector<BankCategoryMapping> result;
    while (statement.step()) {
        result.push_back(read_mapping(statement));
    }
    return result;
}

void ImportRepository::register_bank_category(std::string_view profile, std::string_view name) {
    db_.prepare("INSERT OR IGNORE INTO bank_categories (profile, name) VALUES (?, ?)")
        .bind(1, profile)
        .bind(2, name)
        .run();
}

void ImportRepository::set_mapping(const BankCategoryMapping& mapping) {
    db_.prepare("INSERT INTO bank_categories (profile, name, category_id, ignored) "
                "VALUES (?, ?, ?, ?) ON CONFLICT (profile, name) DO UPDATE SET "
                "category_id = excluded.category_id, ignored = excluded.ignored")
        .bind(1, mapping.profile)
        .bind(2, mapping.name)
        .bind(3, mapping.category_id)
        .bind(4, std::int64_t{mapping.ignored ? 1 : 0})
        .run();
}

std::int64_t ImportRepository::apply_mapping(const BankCategoryMapping& mapping) {
    auto statement = db_.prepare(R"sql(
        UPDATE transactions
           SET category_id = ?1,
               category_source = CASE WHEN ?1 IS NULL THEN 'none' ELSE 'import' END
         WHERE bank_category = ?2 COLLATE NOCASE
           AND category_source IN ('none', 'import')
           AND import_batch_id IN (SELECT id FROM import_batches
                                    WHERE profile = ?3 COLLATE NOCASE))sql");
    statement.bind(1, mapping.category_id).bind(2, mapping.name).bind(3, mapping.profile);
    statement.run();
    return db_.changes();
}

} // namespace finance::storage
