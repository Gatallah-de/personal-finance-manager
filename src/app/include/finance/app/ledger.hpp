#pragma once

#include <finance/core/types.hpp>
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::app {

/// Input for a manually entered transaction. Accounts and categories are given by name.
struct NewTransaction {
    std::string account; // empty: the only account, if there is exactly one
    core::Date date{};
    core::Money amount;
    std::string payee;
    std::string purpose;
    std::string notes;
    std::string category; // empty: categorised automatically (rules, own transfers)
};

/// Fields to change; unset fields stay as they are.
struct TransactionPatch {
    std::optional<std::string> account;
    std::optional<core::Date> date;
    std::optional<core::Money> amount;
    std::optional<std::string> payee;
    std::optional<std::string> purpose;
    std::optional<std::string> notes;
    std::optional<std::string> category; // set a category (by name)
    bool clear_category = false;
    bool auto_category = false; // hand the category back to automatic categorisation
};

struct TransactionQuery {
    std::string account;  // name; empty = all
    std::string category; // name; empty = all
    bool uncategorized_only = false;
    std::optional<core::Date> from;
    std::optional<core::Date> to;
    std::optional<core::Money> min_amount;
    std::optional<core::Money> max_amount;
    std::string search;
    std::size_t limit = 0;
};

/// Accounts, categories and transactions: validation and name resolution on top of the
/// repositories. Every method that writes runs in one database transaction. Invalid input
/// raises UserError.
class Ledger {
public:
    explicit Ledger(storage::Database& db);

    // Accounts
    core::Account add_account(std::string_view name, std::string_view iban,
                              std::string_view currency = "EUR");
    void remove_account(std::string_view name);
    [[nodiscard]] std::vector<core::Account> accounts();
    [[nodiscard]] core::Account account(std::string_view name);
    [[nodiscard]] std::vector<storage::AccountStats> account_stats();

    // Categories
    core::Category add_category(std::string_view name, core::CategoryKind kind);
    /// Returns how many transactions became uncategorised.
    std::int64_t remove_category(std::string_view name);
    [[nodiscard]] std::vector<core::Category> categories();
    [[nodiscard]] core::Category category(std::string_view name);
    [[nodiscard]] std::map<core::Id, std::int64_t> category_transaction_counts();

    // Transactions
    core::Transaction add_transaction(const NewTransaction& input);
    core::Transaction update_transaction(core::Id id, const TransactionPatch& patch);
    /// Deletes and returns the deleted transaction.
    core::Transaction remove_transaction(core::Id id);
    [[nodiscard]] core::Transaction transaction(core::Id id);
    [[nodiscard]] std::vector<core::Transaction> find_transactions(const TransactionQuery& query);

private:
    core::Account resolve_account(std::string_view name);
    void apply_automatic_category(core::Transaction& t);

    storage::Database& db_;
    storage::AccountRepository accounts_;
    storage::CategoryRepository categories_;
    storage::TransactionRepository transactions_;
};

} // namespace finance::app
