#include <finance/app/categorizer.hpp>
#include <finance/app/errors.hpp>
#include <finance/app/ledger.hpp>
#include <finance/core/iban.hpp>
#include <finance/core/text.hpp>

#include <string>

namespace finance::app {

namespace {

std::string required_name(std::string_view name, std::string_view what) {
    const auto trimmed = core::trim(name);
    if (trimmed.empty()) {
        throw UserError(std::string(what) + " name must not be empty");
    }
    return std::string(trimmed);
}

std::string in_quotes(std::string_view text) {
    return "'" + std::string(text) + "'";
}

} // namespace

Ledger::Ledger(storage::Database& db)
    : db_(db), accounts_(db), categories_(db), transactions_(db) {}

// --- Accounts ---------------------------------------------------------------------------

core::Account Ledger::add_account(std::string_view name, std::string_view iban,
                                  std::string_view currency) {
    core::Account account;
    account.name = required_name(name, "account");
    account.iban = core::normalize_iban(iban);
    if (!account.iban.empty() && !core::is_valid_iban(account.iban)) {
        throw UserError("invalid IBAN " + in_quotes(iban) + " (checksum or format is wrong)");
    }
    account.currency = core::to_upper_ascii(core::trim(currency));
    if (account.currency.size() != 3 ||
        account.currency.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos) {
        throw UserError("currency must be a three-letter code such as EUR, got " +
                        in_quotes(currency));
    }

    storage::TransactionGuard transaction(db_);
    if (accounts_.find_by_name(account.name)) {
        throw UserError("an account named " + in_quotes(account.name) + " already exists");
    }
    account.id = accounts_.insert(account);
    transaction.commit();
    return account;
}

void Ledger::remove_account(std::string_view name) {
    storage::TransactionGuard transaction(db_);
    const auto account = this->account(name);
    storage::TransactionFilter filter;
    filter.account_id = account.id;
    filter.limit = 1;
    if (!transactions_.query(filter).empty()) {
        throw UserError("account " + in_quotes(account.name) +
                        " still has transactions; delete them first");
    }
    accounts_.remove(account.id);
    transaction.commit();
}

std::vector<core::Account> Ledger::accounts() {
    return accounts_.list();
}

core::Account Ledger::account(std::string_view name) {
    if (auto found = accounts_.find_by_name(core::trim(name))) {
        return *found;
    }
    throw UserError("no account named " + in_quotes(core::trim(name)));
}

std::vector<storage::AccountStats> Ledger::account_stats() {
    return accounts_.stats();
}

core::Account Ledger::resolve_account(std::string_view name) {
    if (!core::trim(name).empty()) {
        return account(name);
    }
    auto all = accounts_.list();
    if (all.size() == 1) {
        return all.front();
    }
    if (all.empty()) {
        throw UserError("there are no accounts yet; create one first");
    }
    throw UserError("there are " + std::to_string(all.size()) +
                    " accounts; specify which one to use");
}

// --- Categories -------------------------------------------------------------------------

core::Category Ledger::add_category(std::string_view name, core::CategoryKind kind) {
    core::Category category;
    category.name = required_name(name, "category");
    category.kind = kind;

    storage::TransactionGuard transaction(db_);
    if (categories_.find_by_name(category.name)) {
        throw UserError("a category named " + in_quotes(category.name) + " already exists");
    }
    category.id = categories_.insert(category);
    transaction.commit();
    return category;
}

std::int64_t Ledger::remove_category(std::string_view name) {
    storage::TransactionGuard transaction(db_);
    const auto category = this->category(name);
    const auto counts = categories_.transaction_counts();
    const auto it = counts.find(category.id);
    categories_.remove(category.id);
    transaction.commit();
    return it == counts.end() ? 0 : it->second;
}

std::vector<core::Category> Ledger::categories() {
    return categories_.list();
}

core::Category Ledger::category(std::string_view name) {
    if (auto found = categories_.find_by_name(core::trim(name))) {
        return *found;
    }
    throw UserError("no category named " + in_quotes(core::trim(name)));
}

std::map<core::Id, std::int64_t> Ledger::category_transaction_counts() {
    return categories_.transaction_counts();
}

// --- Transactions -----------------------------------------------------------------------

core::Transaction Ledger::add_transaction(const NewTransaction& input) {
    if (!input.date.ok()) {
        throw UserError("invalid date");
    }
    if (input.amount.is_zero()) {
        throw UserError("amount must not be zero");
    }
    if (core::trim(input.payee).empty()) {
        throw UserError("payee must not be empty");
    }

    storage::TransactionGuard guard(db_);
    core::Transaction t;
    t.account_id = resolve_account(input.account).id;
    t.booking_date = input.date;
    t.amount = input.amount;
    t.payee = std::string(core::trim(input.payee));
    t.purpose = std::string(core::trim(input.purpose));
    t.notes = std::string(core::trim(input.notes));
    if (!core::trim(input.category).empty()) {
        t.category_id = category(input.category).id;
        t.category_source = core::CategorySource::Manual;
    } else {
        apply_automatic_category(t);
    }
    t.id = transactions_.insert(t);
    guard.commit();
    return t;
}

core::Transaction Ledger::update_transaction(core::Id id, const TransactionPatch& patch) {
    if ((patch.category ? 1 : 0) + (patch.clear_category ? 1 : 0) + (patch.auto_category ? 1 : 0) >
        1) {
        throw UserError("choose one of: set the category, clear it, or categorise automatically");
    }

    storage::TransactionGuard guard(db_);
    core::Transaction t = transaction(id);
    if (patch.account) {
        t.account_id = account(*patch.account).id;
    }
    if (patch.date) {
        if (!patch.date->ok()) {
            throw UserError("invalid date");
        }
        t.booking_date = *patch.date;
    }
    if (patch.amount) {
        if (patch.amount->is_zero()) {
            throw UserError("amount must not be zero");
        }
        t.amount = *patch.amount;
    }
    if (patch.payee) {
        if (core::trim(*patch.payee).empty()) {
            throw UserError("payee must not be empty");
        }
        t.payee = std::string(core::trim(*patch.payee));
    }
    if (patch.purpose) {
        t.purpose = std::string(core::trim(*patch.purpose));
    }
    if (patch.notes) {
        t.notes = std::string(core::trim(*patch.notes));
    }
    if (patch.category) {
        t.category_id = category(*patch.category).id;
        t.category_source = core::CategorySource::Manual;
        t.rule_id.reset();
    }
    if (patch.clear_category) {
        // Clearing is also a manual decision, but "manual + no category" cannot be stored;
        // the row simply becomes uncategorised and rules may categorise it again.
        t.category_id.reset();
        t.category_source = core::CategorySource::None;
        t.rule_id.reset();
    }
    const bool matched_fields_changed =
        patch.account || patch.amount || patch.payee || patch.purpose;
    if (patch.auto_category ||
        (matched_fields_changed && !patch.category && !patch.clear_category &&
         t.category_source != core::CategorySource::Manual)) {
        apply_automatic_category(t);
    }
    transactions_.update(t);
    guard.commit();
    return t;
}

void Ledger::apply_automatic_category(core::Transaction& t) {
    std::string profile;
    if (t.import_batch_id) {
        if (const auto batch = storage::ImportRepository(db_).find_batch(*t.import_batch_id)) {
            profile = batch->profile;
        }
    }
    const auto decision =
        Categorizer(db_).categorize({t.account_id, t.amount, t.payee, t.purpose,
                                     t.counterparty_iban, t.bank_category, profile});
    t.category_id = decision.category_id;
    t.category_source = decision.source;
    t.rule_id = decision.rule_id;
}

core::Transaction Ledger::remove_transaction(core::Id id) {
    storage::TransactionGuard guard(db_);
    core::Transaction t = transaction(id);
    transactions_.remove(id);
    guard.commit();
    return t;
}

core::Transaction Ledger::transaction(core::Id id) {
    if (auto found = transactions_.find(id)) {
        return *found;
    }
    throw UserError("no transaction with id " + std::to_string(id));
}

std::vector<core::Transaction> Ledger::find_transactions(const TransactionQuery& query) {
    storage::TransactionFilter filter;
    if (!core::trim(query.account).empty()) {
        filter.account_id = account(query.account).id;
    }
    if (query.uncategorized_only && !core::trim(query.category).empty()) {
        throw UserError("cannot filter by a category and for uncategorised at the same time");
    }
    if (!core::trim(query.category).empty()) {
        filter.category_id = category(query.category).id;
    }
    filter.uncategorized_only = query.uncategorized_only;
    filter.from = query.from;
    filter.to = query.to;
    if (query.from && query.to && *query.from > *query.to) {
        throw UserError("the start date is after the end date");
    }
    filter.min_amount = query.min_amount;
    filter.max_amount = query.max_amount;
    filter.search = query.search;
    filter.limit = query.limit;
    return transactions_.query(filter);
}

} // namespace finance::app
