#include <finance/app/errors.hpp>
#include <finance/app/rules.hpp>
#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>
#include <finance/storage/rule_repository.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <algorithm>

namespace finance::app {

namespace {

core::Id category_id(storage::Database& db, std::string_view name) {
    const auto category = storage::CategoryRepository(db).find_by_name(core::trim(name));
    if (!category) {
        throw UserError("no category named '" + std::string(core::trim(name)) + "'");
    }
    return category->id;
}

core::Id account_id(storage::Database& db, std::string_view name) {
    const auto account = storage::AccountRepository(db).find_by_name(core::trim(name));
    if (!account) {
        throw UserError("no account named '" + std::string(core::trim(name)) + "'");
    }
    return account->id;
}

} // namespace

RuleService::RuleService(storage::Database& db) : db_(db) {}

void RuleService::validate(const core::Rule& rule) {
    if (const auto error = core::validate_rule(rule); !error.empty()) {
        throw UserError(error);
    }
}

core::Rule RuleService::to_rule(const RuleSpec& spec, bool require_category) {
    core::Rule rule;
    rule.pattern = std::string(core::trim(spec.pattern));
    rule.field = spec.field;
    rule.match = spec.match;
    rule.min_amount = spec.min_amount;
    rule.max_amount = spec.max_amount;
    rule.priority = spec.priority;
    rule.enabled = spec.enabled;
    if (!core::trim(spec.account).empty()) {
        rule.account_id = account_id(db_, spec.account);
    }
    if (require_category || !core::trim(spec.category).empty()) {
        if (core::trim(spec.category).empty()) {
            throw UserError("the rule needs a category");
        }
        rule.category_id = category_id(db_, spec.category);
    }
    validate(rule);
    return rule;
}

RuleChangeResult RuleService::add(const RuleSpec& spec, bool dry_run) {
    storage::TransactionGuard guard(db_);
    RuleChangeResult result;
    result.rule = to_rule(spec, true);
    result.rule.id = storage::RuleRepository(db_).insert(result.rule);
    result.applied = recategorize_all(db_);
    if (!dry_run) {
        guard.commit();
    }
    return result;
}

RuleChangeResult RuleService::update(core::Id id, const RulePatch& patch, bool dry_run) {
    if ((patch.min_amount && patch.clear_min_amount) ||
        (patch.max_amount && patch.clear_max_amount) || (patch.account && patch.clear_account)) {
        throw UserError("cannot set and clear the same field at once");
    }
    storage::TransactionGuard guard(db_);
    core::Rule rule = this->rule(id);
    if (patch.pattern) {
        rule.pattern = std::string(core::trim(*patch.pattern));
    }
    if (patch.category) {
        rule.category_id = category_id(db_, *patch.category);
    }
    if (patch.field) {
        rule.field = *patch.field;
    }
    if (patch.match) {
        rule.match = *patch.match;
    }
    if (patch.min_amount) {
        rule.min_amount = patch.min_amount;
    }
    if (patch.clear_min_amount) {
        rule.min_amount.reset();
    }
    if (patch.max_amount) {
        rule.max_amount = patch.max_amount;
    }
    if (patch.clear_max_amount) {
        rule.max_amount.reset();
    }
    if (patch.account) {
        rule.account_id = account_id(db_, *patch.account);
    }
    if (patch.clear_account) {
        rule.account_id.reset();
    }
    if (patch.priority) {
        rule.priority = *patch.priority;
    }
    if (patch.enabled) {
        rule.enabled = *patch.enabled;
    }
    validate(rule);
    storage::RuleRepository(db_).update(rule);

    RuleChangeResult result{rule, recategorize_all(db_)};
    if (!dry_run) {
        guard.commit();
    }
    return result;
}

RuleChangeResult RuleService::remove(core::Id id, bool dry_run) {
    storage::TransactionGuard guard(db_);
    RuleChangeResult result;
    result.rule = rule(id);
    storage::RuleRepository(db_).remove(id);
    result.applied = recategorize_all(db_);
    if (!dry_run) {
        guard.commit();
    }
    return result;
}

std::vector<core::Rule> RuleService::list() {
    return storage::RuleRepository(db_).list();
}

core::Rule RuleService::rule(core::Id id) {
    if (auto found = storage::RuleRepository(db_).find(id)) {
        return *found;
    }
    throw UserError("no rule with id " + std::to_string(id));
}

std::map<core::Id, std::int64_t> RuleService::usage_counts() {
    return storage::RuleRepository(db_).usage_counts();
}

std::vector<core::Transaction> RuleService::preview(const RuleSpec& spec, std::size_t limit) {
    core::Rule rule = to_rule(spec, false);
    rule.enabled = true;
    const core::CompiledRule compiled(rule);
    std::vector<core::Transaction> matches;
    for (auto& t : storage::TransactionRepository(db_).query({})) {
        if (compiled.matches({t.account_id, t.amount, t.payee, t.purpose})) {
            matches.push_back(std::move(t));
            if (limit > 0 && matches.size() >= limit) {
                break;
            }
        }
    }
    return matches;
}

RecategorizeReport RuleService::apply(bool dry_run) {
    storage::TransactionGuard guard(db_);
    auto report = recategorize_all(db_);
    if (!dry_run) {
        guard.commit();
    }
    return report;
}

std::vector<PayeeSuggestion> RuleService::suggest(std::size_t limit) {
    struct Group {
        std::map<std::string, std::size_t> spellings;
        PayeeSuggestion suggestion;
    };
    std::map<std::string, Group> groups;
    storage::TransactionFilter filter;
    filter.uncategorized_only = true;
    for (const auto& t : storage::TransactionRepository(db_).query(filter)) {
        // Grouped by display name, so "REWE Markt GmbH" and "REWE MARKT" count together; a
        // contains rule for the display name matches every original spelling.
        const std::string name = core::display_payee(t.payee);
        const std::string key = core::fold_case(name);
        if (key.empty()) {
            continue;
        }
        auto& group = groups[key];
        ++group.spellings[name];
        ++group.suggestion.count;
        group.suggestion.total += t.amount;
    }

    std::vector<PayeeSuggestion> result;
    for (auto& [key, group] : groups) {
        const auto most_common =
            std::max_element(group.spellings.begin(), group.spellings.end(),
                             [](const auto& a, const auto& b) { return a.second < b.second; });
        group.suggestion.payee = most_common->first;
        result.push_back(std::move(group.suggestion));
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        if (a.count != b.count) {
            return a.count > b.count;
        }
        const auto abs = [](core::Money m) { return m.is_negative() ? -m.cents() : m.cents(); };
        return abs(a.total) > abs(b.total);
    });
    if (limit > 0 && result.size() > limit) {
        result.resize(limit);
    }
    return result;
}

} // namespace finance::app
