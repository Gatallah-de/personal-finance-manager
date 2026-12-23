#include <finance/app/categorizer.hpp>
#include <finance/app/config.hpp>
#include <finance/app/errors.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>
#include <finance/storage/rule_repository.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <algorithm>
#include <stdexcept>

namespace finance::app {

namespace {

std::string fold(std::string_view text) {
    return core::fold_case(core::normalize_spaces(text));
}

std::optional<core::Id> find_transfer_category(storage::CategoryRepository& categories) {
    std::optional<core::Id> fallback;
    for (const auto& c : categories.list()) {
        if (c.kind != core::CategoryKind::Transfer) {
            continue;
        }
        if (fold(c.name) == "transfer") {
            return c.id;
        }
        if (!fallback) {
            fallback = c.id;
        }
    }
    return fallback;
}

core::RuleSet load_rules(storage::Database& db) {
    try {
        return core::RuleSet(storage::RuleRepository(db).list());
    } catch (const std::invalid_argument& e) {
        // Only possible if the database was edited by hand (rules are validated on save).
        throw UserError(std::string("a stored rule is invalid: ") + e.what());
    }
}

} // namespace

Categorizer::Categorizer(storage::Database& db) : rules_(load_rules(db)) {
    for (const auto& name : Config(db).own_names()) {
        own_names_.push_back(fold(name));
    }
    for (const auto& account : storage::AccountRepository(db).list()) {
        if (!account.iban.empty()) {
            own_ibans_[account.iban] = account.id;
        }
    }
    storage::CategoryRepository categories(db);
    transfer_category_ = find_transfer_category(categories);
    for (auto& mapping : storage::ImportRepository(db).list_mappings()) {
        mappings_[{fold(mapping.profile), fold(mapping.name)}] = mapping;
    }
}

Categorization Categorizer::categorize(const CategorizeInput& input) const {
    Categorization result;

    if (transfer_category_) {
        const auto iban = own_ibans_.find(std::string(input.counterparty_iban));
        const bool own_iban = iban != own_ibans_.end() && iban->second != input.account_id;
        const std::string payee = fold(input.payee);
        const bool own_name = !payee.empty() && std::find(own_names_.begin(), own_names_.end(),
                                                          payee) != own_names_.end();
        if (own_iban || own_name) {
            result.category_id = transfer_category_;
            result.source = core::CategorySource::Rule;
            result.transfer = true;
        }
    }

    if (!input.bank_category.empty() && !input.profile.empty()) {
        const auto it = mappings_.find({fold(input.profile), fold(input.bank_category)});
        result.bank_category_unknown = it == mappings_.end();
        result.bank_category_unmapped = result.bank_category_unknown || it->second.unmapped();
        if (!result.category_id && it != mappings_.end() && it->second.category_id) {
            // Kept unless a rule matches below.
            result.category_id = it->second.category_id;
            result.source = core::CategorySource::Import;
        }
    }

    if (!result.transfer) {
        const core::RuleSubject subject{input.account_id, input.amount, input.payee, input.purpose};
        if (const auto* rule = rules_.first_match(subject)) {
            result.category_id = rule->category_id;
            result.source = core::CategorySource::Rule;
            result.rule_id = rule->id;
        }
    }
    return result;
}

RecategorizeReport recategorize_all(storage::Database& db) {
    const Categorizer categorizer(db);
    std::map<core::Id, std::string> batch_profiles;
    for (const auto& batch : storage::ImportRepository(db).list_batches()) {
        batch_profiles[batch.id] = batch.profile;
    }

    storage::TransactionRepository transactions(db);
    RecategorizeReport report;
    for (const auto& t : transactions.query({})) {
        if (t.category_source == core::CategorySource::Manual) {
            continue;
        }
        ++report.examined;
        const std::string profile =
            t.import_batch_id ? batch_profiles[*t.import_batch_id] : std::string();
        const auto decision =
            categorizer.categorize({t.account_id, t.amount, t.payee, t.purpose, t.counterparty_iban,
                                    t.bank_category, profile});
        if (decision.category_id == t.category_id && decision.source == t.category_source &&
            decision.rule_id == t.rule_id) {
            continue;
        }
        transactions.set_category(t.id, decision.category_id, decision.source, decision.rule_id);
        report.changes.push_back({t, decision.category_id, decision.source, decision.rule_id});
    }
    return report;
}

} // namespace finance::app
