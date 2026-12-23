#pragma once

#include <finance/app/categorizer.hpp>
#include <finance/core/rules.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::app {

/// A rule as the user describes it: category and account by name.
struct RuleSpec {
    std::string pattern;
    std::string category; // required for add; ignored by preview
    core::RuleField field = core::RuleField::Any;
    core::MatchType match = core::MatchType::Contains;
    std::optional<core::Money> min_amount;
    std::optional<core::Money> max_amount;
    std::string account; // empty: any account
    int priority = 100;
    bool enabled = true;
};

/// Fields to change; unset fields stay as they are.
struct RulePatch {
    std::optional<std::string> pattern;
    std::optional<std::string> category;
    std::optional<core::RuleField> field;
    std::optional<core::MatchType> match;
    std::optional<core::Money> min_amount;
    bool clear_min_amount = false;
    std::optional<core::Money> max_amount;
    bool clear_max_amount = false;
    std::optional<std::string> account;
    bool clear_account = false;
    std::optional<int> priority;
    std::optional<bool> enabled;
};

struct RuleChangeResult {
    core::Rule rule;            // as saved (or as it was, for remove)
    RecategorizeReport applied; // automatic categories that changed as a consequence
};

struct PayeeSuggestion {
    std::string payee; // most frequent spelling
    std::size_t count = 0;
    core::Money total;
};

/// Categorisation rules. Adding, changing or deleting a rule immediately re-categorises
/// every transaction that was not categorised by hand, so automatic categories always
/// reflect the current rules. With dry_run nothing is saved, but the report shows what
/// would change.
class RuleService {
public:
    explicit RuleService(storage::Database& db);

    RuleChangeResult add(const RuleSpec& spec, bool dry_run = false);
    RuleChangeResult update(core::Id id, const RulePatch& patch, bool dry_run = false);
    RuleChangeResult remove(core::Id id, bool dry_run = false);

    [[nodiscard]] std::vector<core::Rule> list();
    [[nodiscard]] core::Rule rule(core::Id id);
    /// Transactions currently categorised by each rule.
    [[nodiscard]] std::map<core::Id, std::int64_t> usage_counts();

    /// Transactions the rule would match, whatever their current category (newest first).
    [[nodiscard]] std::vector<core::Transaction> preview(const RuleSpec& spec,
                                                         std::size_t limit = 0);
    /// Re-runs categorisation for all non-manual transactions, e.g. after changing the
    /// own-names setting.
    RecategorizeReport apply(bool dry_run = false);
    /// The most frequent payees among uncategorised transactions: candidates for rules.
    [[nodiscard]] std::vector<PayeeSuggestion> suggest(std::size_t limit = 10);

private:
    core::Rule to_rule(const RuleSpec& spec, bool require_category);
    void validate(const core::Rule& rule);

    storage::Database& db_;
};

} // namespace finance::app
