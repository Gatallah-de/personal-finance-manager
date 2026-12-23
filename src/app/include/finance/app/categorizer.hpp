#pragma once

#include <finance/core/rules.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/import_repository.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace finance::app {

struct CategorizeInput {
    core::Id account_id = 0;
    core::Money amount;
    std::string_view payee;
    std::string_view purpose;
    std::string_view counterparty_iban;
    std::string_view bank_category;
    std::string_view profile; // import profile the row came from; empty for manual entries
};

struct Categorization {
    std::optional<core::Id> category_id;
    core::CategorySource source = core::CategorySource::None;
    std::optional<core::Id> rule_id;     // set when a user rule matched
    bool transfer = false;               // between the user's own accounts (built-in rule)
    bool bank_category_unknown = false;  // bank category not in the mapping table yet
    bool bank_category_unmapped = false; // known or unknown, but not mapped (and not ignored)
};

/// Decides the automatic category of a transaction. Precedence:
///   1. transfer between own accounts: counterparty IBAN of another own account, or payee in
///      the `own_names` setting -> the Transfer category (source Rule, no rule id)
///   2. the first matching user rule (source Rule)
///   3. the bank's own category via the mapping table of the row's import profile (Import)
///   4. none
/// Manual categories are the caller's business: they are never passed here.
///
/// Loads rules, settings and mappings once; create a new one after changing them.
class Categorizer {
public:
    explicit Categorizer(storage::Database& db);

    [[nodiscard]] Categorization categorize(const CategorizeInput& input) const;

private:
    core::RuleSet rules_;
    std::vector<std::string> own_names_;        // folded
    std::map<std::string, core::Id> own_ibans_; // IBAN -> account
    std::optional<core::Id> transfer_category_;
    std::map<std::pair<std::string, std::string>, storage::BankCategoryMapping>
        mappings_; // (folded profile, folded name)
};

struct CategoryChange {
    core::Transaction before;
    std::optional<core::Id> category_id;
    core::CategorySource source = core::CategorySource::None;
    std::optional<core::Id> rule_id;
};

struct RecategorizeReport {
    std::size_t examined = 0; // transactions not categorised by hand
    std::vector<CategoryChange> changes;
};

/// Re-runs automatic categorisation on every transaction that was not categorised by hand
/// and stores the changes. Must be called inside a transaction (TransactionGuard).
RecategorizeReport recategorize_all(storage::Database& db);

} // namespace finance::app
