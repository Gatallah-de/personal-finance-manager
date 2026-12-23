#include <finance/storage/account_repository.hpp>

namespace finance::storage {

namespace {

constexpr std::string_view kColumns = "id, name, iban, currency";

core::Account read_account(const Statement& row) {
    return core::Account{row.column_int64(0), row.column_text(1), row.column_text(2),
                         row.column_text(3)};
}

} // namespace

core::Id AccountRepository::insert(const core::Account& account) {
    auto statement = db_.prepare("INSERT INTO accounts (name, iban, currency) VALUES (?, ?, ?)");
    statement.bind(1, account.name).bind(2, account.iban).bind(3, account.currency).run();
    return db_.last_insert_rowid();
}

void AccountRepository::remove(core::Id id) {
    db_.prepare("DELETE FROM accounts WHERE id = ?").bind(1, id).run();
}

std::vector<core::Account> AccountRepository::list() {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM accounts ORDER BY name");
    std::vector<core::Account> accounts;
    while (statement.step()) {
        accounts.push_back(read_account(statement));
    }
    return accounts;
}

std::optional<core::Account> AccountRepository::find(core::Id id) {
    auto statement = db_.prepare("SELECT " + std::string(kColumns) + " FROM accounts WHERE id = ?");
    statement.bind(1, id);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_account(statement);
}

std::optional<core::Account> AccountRepository::find_by_name(std::string_view name) {
    // The column is declared COLLATE NOCASE, so = compares case-insensitively.
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM accounts WHERE name = ?");
    statement.bind(1, name);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_account(statement);
}

std::optional<core::Account> AccountRepository::find_by_iban(std::string_view iban) {
    if (iban.empty()) {
        return std::nullopt;
    }
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM accounts WHERE iban = ?");
    statement.bind(1, iban);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_account(statement);
}

std::vector<AccountStats> AccountRepository::stats() {
    auto statement = db_.prepare(R"sql(
        SELECT a.id, COUNT(t.id), COALESCE(SUM(t.amount_cents), 0)
          FROM accounts a
          LEFT JOIN transactions t ON t.account_id = a.id
         GROUP BY a.id
         ORDER BY a.name)sql");
    std::vector<AccountStats> result;
    while (statement.step()) {
        result.push_back({statement.column_int64(0), statement.column_int64(1),
                          core::Money::from_cents(statement.column_int64(2))});
    }
    return result;
}

} // namespace finance::storage
