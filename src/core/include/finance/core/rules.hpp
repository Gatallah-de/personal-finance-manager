#pragma once

#include <finance/core/money.hpp>
#include <finance/core/types.hpp>

#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace finance::core {

enum class RuleField { Any, Payee, Purpose };
enum class MatchType { Contains, Equals, Regex };

std::string_view to_string(RuleField field) noexcept;
std::optional<RuleField> parse_rule_field(std::string_view text);
std::string_view to_string(MatchType match) noexcept;
std::optional<MatchType> parse_match_type(std::string_view text);

/// "If the payee contains REWE, the category is Groceries." Rules are tried in order of
/// `priority` (lower first, then id); the first enabled rule that matches wins.
///
/// Text matching ignores case (including umlauts) and runs of whitespace. Amount bounds are
/// inclusive and signed (expenses are negative): `max_amount = -100.00` matches spending of
/// 100 or more.
struct Rule {
    Id id = 0;
    int priority = 100;
    bool enabled = true;
    RuleField field = RuleField::Any;
    MatchType match = MatchType::Contains;
    std::string pattern;
    std::optional<Money> min_amount;
    std::optional<Money> max_amount;
    std::optional<Id> account_id; // only transactions of this account
    Id category_id = 0;
};

/// The parts of a transaction rules look at.
struct RuleSubject {
    Id account_id = 0;
    Money amount;
    std::string_view payee;
    std::string_view purpose;
};

/// Empty if the rule can be used, else a message (e.g. an invalid regular expression).
std::string validate_rule(const Rule& rule);

/// A rule prepared for matching (pattern folded, regex compiled).
class CompiledRule {
public:
    /// Throws std::invalid_argument with validate_rule's message if the rule is invalid.
    explicit CompiledRule(Rule rule);

    [[nodiscard]] bool matches(const RuleSubject& subject) const;
    [[nodiscard]] const Rule& rule() const noexcept { return rule_; }

private:
    [[nodiscard]] bool matches_text(std::string_view text) const;

    Rule rule_;
    std::string folded_pattern_;
    std::optional<std::wregex> regex_; // on wide characters, so "." matches one letter
};

/// The enabled rules in evaluation order.
class RuleSet {
public:
    RuleSet() = default;
    explicit RuleSet(const std::vector<Rule>& rules);

    /// The first matching rule, or nullptr.
    [[nodiscard]] const Rule* first_match(const RuleSubject& subject) const;
    [[nodiscard]] bool empty() const noexcept { return rules_.empty(); }

private:
    std::vector<CompiledRule> rules_;
};

} // namespace finance::core
