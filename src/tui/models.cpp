#include <finance/app/config.hpp>
#include <finance/app/errors.hpp>
#include <finance/app/paths.hpp>
#include <finance/core/money.hpp>
#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/database.hpp>
#include <finance/tui/models.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <map>

namespace finance::tui {

namespace {

constexpr const char* kAllAccounts = "All accounts";
constexpr const char* kAllCategories = "All categories";
constexpr const char* kUncategorized = "Uncategorised";
constexpr const char* kAutomatic = "(automatic)";

/// Runs an action, turning service errors into a status message.
template <typename F>
bool guarded(Status& status, F&& action) {
    try {
        action();
        return true;
    } catch (const app::UserError& e) {
        status.fail(e.what());
    } catch (const storage::DatabaseError& e) {
        status.fail(std::string("database error: ") + e.what());
    } catch (const std::exception& e) {
        status.fail(e.what());
    }
    return false;
}

/// Pads or truncates to a display width (in code points).
std::string fit(std::string_view text, std::size_t width, bool right = false) {
    std::string value = core::utf8_truncate(text, width);
    const std::size_t used = core::utf8_width(value);
    const std::string padding(width > used ? width - used : 0, ' ');
    return right ? padding + value : value + padding;
}

std::string amount_text(core::Money amount, core::NumberFormat numbers) {
    return core::format_money(amount, numbers);
}

std::optional<core::Money> optional_amount(const std::string& text, const char* what,
                                           Status& status, bool& ok) {
    if (core::trim(text).empty()) {
        return std::nullopt;
    }
    if (auto value = core::parse_money_lenient(core::trim(text))) {
        return value;
    }
    status.fail(std::string("invalid ") + what + " '" + text + "'");
    ok = false;
    return std::nullopt;
}

std::string category_hint(const core::Transaction& t) {
    switch (t.category_source) {
    case core::CategorySource::Manual:
        return "manual";
    case core::CategorySource::Rule:
        return t.rule_id ? "rule #" + std::to_string(*t.rule_id) : "transfer";
    case core::CategorySource::Import:
        return "bank";
    case core::CategorySource::None:
        break;
    }
    return "";
}

std::optional<std::chrono::year_month> parse_month(std::string_view text) {
    const auto date = core::parse_iso_date(std::string(core::trim(text)) + "-01");
    if (!date) {
        return std::nullopt;
    }
    return date->year() / date->month();
}

} // namespace

// --- TransactionListModel -----------------------------------------------------------------

TransactionListModel::TransactionListModel(storage::Database& db) : db_(db), ledger_(db) {
    load_choices();
}

void TransactionListModel::load_choices() {
    account_choices_ = {kAllAccounts};
    for (const auto& a : ledger_.accounts()) {
        account_choices_.push_back(a.name);
    }
    category_filter_choices_ = {kAllCategories, kUncategorized};
    categories_.clear();
    for (const auto& c : ledger_.categories()) {
        category_filter_choices_.push_back(c.name);
        categories_.push_back(c.name);
    }
    std::sort(categories_.begin(), categories_.end(),
              [](const auto& a, const auto& b) { return core::fold_case(a) < core::fold_case(b); });
    account_index = std::clamp(account_index, 0, static_cast<int>(account_choices_.size()) - 1);
    category_index =
        std::clamp(category_index, 0, static_cast<int>(category_filter_choices_.size()) - 1);
}

void TransactionListModel::reload() {
    const auto previous = selected_id();
    numbers_ = app::Config(db_).number_format();
    load_choices();

    app::TransactionQuery query;
    query.search = search;
    if (account_index > 0) {
        query.account = account_choices_[static_cast<std::size_t>(account_index)];
    }
    if (category_index == 1) {
        query.uncategorized_only = true;
    } else if (category_index > 1) {
        query.category = category_filter_choices_[static_cast<std::size_t>(category_index)];
    }
    if (!core::trim(month).empty()) {
        const auto ym = parse_month(month);
        if (!ym) {
            status.fail("month must look like 2026-12");
            return;
        }
        query.from = *ym / std::chrono::day{1};
        query.to = *ym / std::chrono::last;
    }

    std::vector<core::Transaction> transactions;
    if (!guarded(status, [&] { transactions = ledger_.find_transactions(query); })) {
        return;
    }

    std::map<core::Id, core::Account> accounts;
    for (const auto& a : ledger_.accounts()) {
        accounts[a.id] = a;
    }
    std::map<core::Id, std::string> categories;
    for (const auto& c : ledger_.categories()) {
        categories[c.id] = c.name;
    }

    rows_.clear();
    lines_.clear();
    std::map<std::string, core::Money> totals;
    for (const auto& t : transactions) {
        TransactionRow row;
        row.id = t.id;
        row.date = core::format_iso_date(t.booking_date);
        row.account = accounts[t.account_id].name;
        row.amount = amount_text(t.amount, numbers_);
        row.negative = t.amount.is_negative();
        row.payee = core::display_payee(t.payee);
        row.purpose = core::normalize_spaces(t.purpose);
        row.category = t.category_id ? categories[*t.category_id] : "";
        row.category_hint = category_hint(t);
        totals[accounts[t.account_id].currency] += t.amount;

        lines_.push_back(row.date + "  " + fit(row.amount, 10, true) + "  " + fit(row.payee, 24) +
                         "  " + fit(row.category.empty() ? "-" : row.category, 18) + "  " +
                         core::utf8_truncate(row.purpose, 40));
        rows_.push_back(std::move(row));
    }

    summary_ = std::to_string(rows_.size()) + " transaction(s)";
    for (const auto& [currency, total] : totals) {
        summary_ += ", " + amount_text(total, numbers_) + " " + currency;
    }

    selected = 0;
    if (previous) {
        const auto it = std::find_if(rows_.begin(), rows_.end(),
                                     [&](const auto& r) { return r.id == *previous; });
        if (it != rows_.end()) {
            selected = static_cast<int>(it - rows_.begin());
        }
    }
}

std::optional<core::Id> TransactionListModel::selected_id() const {
    if (selected < 0 || static_cast<std::size_t>(selected) >= rows_.size()) {
        return std::nullopt;
    }
    return rows_[static_cast<std::size_t>(selected)].id;
}

std::string TransactionListModel::summary() const {
    return summary_;
}

bool TransactionListModel::assign_category(const std::string& name) {
    const auto id = selected_id();
    if (!id) {
        status.fail("no transaction selected");
        return false;
    }
    app::TransactionPatch patch;
    patch.category = name;
    if (!guarded(status, [&] { ledger_.update_transaction(*id, patch); })) {
        return false;
    }
    status.ok("Set category of #" + std::to_string(*id) + " to " + name);
    reload();
    return true;
}

bool TransactionListModel::automatic_category() {
    const auto id = selected_id();
    if (!id) {
        status.fail("no transaction selected");
        return false;
    }
    app::TransactionPatch patch;
    patch.auto_category = true;
    core::Transaction updated;
    if (!guarded(status, [&] { updated = ledger_.update_transaction(*id, patch); })) {
        return false;
    }
    status.ok("#" + std::to_string(*id) + " is categorised automatically again");
    reload();
    return true;
}

bool TransactionListModel::remove_selected() {
    const auto id = selected_id();
    if (!id) {
        status.fail("no transaction selected");
        return false;
    }
    if (!guarded(status, [&] { ledger_.remove_transaction(*id); })) {
        return false;
    }
    status.ok("Deleted #" + std::to_string(*id));
    reload();
    selected = std::min(selected, static_cast<int>(rows_.size()) - 1);
    selected = std::max(selected, 0);
    return true;
}

// --- TransactionForm ------------------------------------------------------------------------

TransactionForm::TransactionForm(storage::Database& db) : db_(db), ledger_(db) {
    load_choices();
}

void TransactionForm::load_choices() {
    accounts_.clear();
    for (const auto& a : ledger_.accounts()) {
        accounts_.push_back(a.name);
    }
    categories_ = {kAutomatic};
    std::vector<std::string> names;
    for (const auto& c : ledger_.categories()) {
        names.push_back(c.name);
    }
    std::sort(names.begin(), names.end(),
              [](const auto& a, const auto& b) { return core::fold_case(a) < core::fold_case(b); });
    categories_.insert(categories_.end(), names.begin(), names.end());
}

void TransactionForm::start_new() {
    load_choices();
    editing_.reset();
    date = core::format_iso_date(core::today());
    amount.clear();
    payee.clear();
    purpose.clear();
    notes.clear();
    account_index = 0;
    category_index = 0;
    status = {};
}

bool TransactionForm::start_edit(core::Id id) {
    load_choices();
    numbers_ = app::Config(db_).number_format();
    core::Transaction t;
    if (!guarded(status, [&] { t = ledger_.transaction(id); })) {
        return false;
    }
    editing_ = id;
    date = core::format_iso_date(t.booking_date);
    amount = amount_text(t.amount, numbers_);
    payee = t.payee;
    purpose = t.purpose;
    notes = t.notes;
    account_index = 0;
    for (std::size_t i = 0; i < accounts_.size(); ++i) {
        if (ledger_.account(accounts_[i]).id == t.account_id) {
            account_index = static_cast<int>(i);
        }
    }
    category_index = 0; // automatic, unless chosen by hand
    if (t.category_source == core::CategorySource::Manual && t.category_id) {
        for (std::size_t i = 1; i < categories_.size(); ++i) {
            if (ledger_.category(categories_[i]).id == *t.category_id) {
                category_index = static_cast<int>(i);
            }
        }
    }
    status = {};
    return true;
}

std::optional<core::Id> TransactionForm::save() {
    const auto parsed_date = core::parse_iso_date(core::trim(date));
    if (!parsed_date) {
        status.fail("date must look like 2026-12-24");
        return std::nullopt;
    }
    const auto parsed_amount = core::parse_money_lenient(core::trim(amount));
    if (!parsed_amount) {
        status.fail("amount must look like -12.50 (negative for money out)");
        return std::nullopt;
    }
    if (accounts_.empty()) {
        status.fail("create an account first: finance account add NAME");
        return std::nullopt;
    }
    const std::string account = accounts_[static_cast<std::size_t>(account_index)];
    const bool automatic = category_index == 0;
    const std::string category =
        automatic ? "" : categories_[static_cast<std::size_t>(category_index)];

    std::optional<core::Id> id;
    const bool ok = guarded(status, [&] {
        if (editing_) {
            app::TransactionPatch patch;
            patch.account = account;
            patch.date = *parsed_date;
            patch.amount = *parsed_amount;
            patch.payee = payee;
            patch.purpose = purpose;
            patch.notes = notes;
            if (automatic) {
                patch.auto_category = true;
            } else {
                patch.category = category;
            }
            id = ledger_.update_transaction(*editing_, patch).id;
        } else {
            app::NewTransaction input;
            input.account = account;
            input.date = *parsed_date;
            input.amount = *parsed_amount;
            input.payee = payee;
            input.purpose = purpose;
            input.notes = notes;
            input.category = category;
            id = ledger_.add_transaction(input).id;
        }
    });
    if (!ok) {
        return std::nullopt;
    }
    status.ok((editing_ ? "Saved #" : "Added #") + std::to_string(*id));
    return id;
}

// --- ImportWizard ---------------------------------------------------------------------------

ImportWizard::ImportWizard(storage::Database& db) : db_(db), importer_(db) {
    reload_choices();
}

void ImportWizard::reload_choices() {
    numbers_ = app::Config(db_).number_format();
    profiles_ = {"Detect from the file"};
    profile_names_.clear();
    for (const auto& p : importer_.profiles()) {
        profiles_.push_back(p.name + " - " + p.label);
        profile_names_.push_back(p.name);
    }
    accounts_ = {"Automatic (by IBAN, or the only account)"};
    for (const auto& a : app::Ledger(db_).accounts()) {
        accounts_.push_back(a.name);
    }
    profile_index = std::clamp(profile_index, 0, static_cast<int>(profiles_.size()) - 1);
    account_index = std::clamp(account_index, 0, static_cast<int>(accounts_.size()) - 1);
}

app::ImportOptions ImportWizard::options() const {
    app::ImportOptions o;
    if (profile_index > 0) {
        o.profile = profile_names_[static_cast<std::size_t>(profile_index - 1)];
    }
    if (account_index > 0) {
        o.account = accounts_[static_cast<std::size_t>(account_index)];
    }
    return o;
}

bool ImportWizard::preview() {
    // Paths dropped into a terminal often arrive in quotes.
    std::string file(core::trim(path));
    if (file.size() >= 2 && (file.front() == '"' || file.front() == '\'') &&
        file.back() == file.front()) {
        file = file.substr(1, file.size() - 2);
    }
    if (file.empty()) {
        status.fail("enter the path of a CSV file");
        return false;
    }
    auto o = options();
    o.dry_run = true;
    std::optional<app::ImportReport> result;
    if (!guarded(status, [&] { result = importer_.import_file(app::utf8_to_path(file), o); })) {
        return false;
    }
    path = file;
    report_ = std::move(result);
    step_ = Step::Preview;
    status.ok(report_->imported > 0 ? "Check the preview, then confirm the import"
                                    : "Nothing new in this file");
    return true;
}

bool ImportWizard::confirm() {
    if (step_ != Step::Preview) {
        status.fail("preview the file first");
        return false;
    }
    std::optional<app::ImportReport> result;
    if (!guarded(status,
                 [&] { result = importer_.import_file(app::utf8_to_path(path), options()); })) {
        return false;
    }
    report_ = std::move(result);
    step_ = Step::Done;
    status.ok(report_->batch_id ? "Imported as #" + std::to_string(*report_->batch_id)
                                : "Nothing new to import");
    return true;
}

void ImportWizard::back() {
    step_ = Step::Choose;
    report_.reset();
    status = {};
    reload_choices();
}

std::vector<std::string> ImportWizard::report_lines() const {
    std::vector<std::string> lines;
    if (!report_) {
        return lines;
    }
    const auto& r = *report_;
    lines.push_back("Profile     " + r.profile.name + " (" + r.profile.label + ")");
    lines.push_back("Account     " + r.account.name);
    lines.push_back("Rows        " + std::to_string(r.rows) + " in " + r.file_name);
    lines.push_back(std::string(r.dry_run ? "New         " : "Imported    ") +
                    std::to_string(r.imported));
    lines.push_back("Skipped     " + std::to_string(r.duplicates) + " already imported, " +
                    std::to_string(r.pending) + " pending, " + std::to_string(r.zero) +
                    " with amount 0");
    if (r.imported > 0) {
        lines.push_back("Categories  " + std::to_string(r.by_rule) + " by rules, " +
                        std::to_string(r.by_bank_category) + " from bank categories, " +
                        std::to_string(r.transfers) + " transfer(s), " +
                        std::to_string(r.uncategorized) + " uncategorised");
    }
    for (const auto& [name, count] : r.unmapped_bank_categories) {
        lines.push_back("Unmapped    " + name + " (" + std::to_string(count) + ")");
    }
    if (!r.profile.verified) {
        lines.push_back("Note        profile not verified against a real export yet");
    }
    if (r.previous_import) {
        lines.push_back("Note        this file was imported before (#" +
                        std::to_string(r.previous_import->id) + ")");
    }
    return lines;
}

// --- RulesModel -----------------------------------------------------------------------------

RulesModel::RulesModel(storage::Database& db) : db_(db), service_(db), ledger_(db) {
    reload();
}

const std::vector<std::string>& RulesModel::field_choices() {
    static const std::vector<std::string> choices = {"any", "payee", "purpose"};
    return choices;
}

const std::vector<std::string>& RulesModel::match_choices() {
    static const std::vector<std::string> choices = {"contains", "equals", "regex"};
    return choices;
}

void RulesModel::reload() {
    numbers_ = app::Config(db_).number_format();
    categories_.clear();
    std::map<core::Id, std::string> names;
    for (const auto& c : ledger_.categories()) {
        categories_.push_back(c.name);
        names[c.id] = c.name;
    }
    std::sort(categories_.begin(), categories_.end(),
              [](const auto& a, const auto& b) { return core::fold_case(a) < core::fold_case(b); });

    rules_ = service_.list();
    const auto usage = service_.usage_counts();
    lines_.clear();
    for (const auto& r : rules_) {
        std::string amount;
        if (r.min_amount) {
            amount += ">= " + amount_text(*r.min_amount, numbers_);
        }
        if (r.max_amount) {
            amount += (amount.empty() ? "" : " ") + std::string("<= ") +
                      amount_text(*r.max_amount, numbers_);
        }
        const auto used = usage.find(r.id);
        lines_.push_back(
            fit("#" + std::to_string(r.id), 5) + fit(std::to_string(r.priority), 5) +
            (r.enabled ? "on   " : "off  ") + fit(std::string(core::to_string(r.field)), 8) +
            fit(std::string(core::to_string(r.match)), 9) + fit("\"" + r.pattern + "\"", 26) +
            fit(amount, 20) + fit(names[r.category_id], 18) +
            fit(std::to_string(used == usage.end() ? 0 : used->second), 6, true));
    }
    selected = std::clamp(selected, 0, std::max(0, static_cast<int>(rules_.size()) - 1));
}

void RulesModel::start_new() {
    reload();
    editing_.reset();
    pattern.clear();
    category_index = 0;
    field_index = 0;
    match_index = 0;
    min_amount.clear();
    max_amount.clear();
    priority = "100";
    status = {};
}

bool RulesModel::start_edit() {
    reload();
    if (rules_.empty()) {
        status.fail("no rule selected");
        return false;
    }
    const auto& r = rules_[static_cast<std::size_t>(selected)];
    editing_ = r.id;
    pattern = r.pattern;
    category_index = 0;
    for (std::size_t i = 0; i < categories_.size(); ++i) {
        if (ledger_.category(categories_[i]).id == r.category_id) {
            category_index = static_cast<int>(i);
        }
    }
    field_index = static_cast<int>(r.field);
    match_index = static_cast<int>(r.match);
    min_amount = r.min_amount ? amount_text(*r.min_amount, numbers_) : "";
    max_amount = r.max_amount ? amount_text(*r.max_amount, numbers_) : "";
    priority = std::to_string(r.priority);
    status = {};
    return true;
}

std::optional<app::RuleSpec> RulesModel::spec_from_form() {
    app::RuleSpec spec;
    spec.pattern = pattern;
    if (categories_.empty()) {
        status.fail("there are no categories");
        return std::nullopt;
    }
    spec.category = categories_[static_cast<std::size_t>(category_index)];
    spec.field = static_cast<core::RuleField>(field_index);
    spec.match = static_cast<core::MatchType>(match_index);
    bool ok = true;
    spec.min_amount = optional_amount(min_amount, "minimum amount", status, ok);
    spec.max_amount = optional_amount(max_amount, "maximum amount", status, ok);
    const std::string prio(core::trim(priority));
    int value = 0;
    const auto [end, error] = std::from_chars(prio.data(), prio.data() + prio.size(), value);
    if (prio.empty() || error != std::errc{} || end != prio.data() + prio.size()) {
        status.fail("priority must be a whole number");
        ok = false;
    }
    spec.priority = value;
    if (!ok) {
        return std::nullopt;
    }
    return spec;
}

std::optional<app::RuleChangeResult> RulesModel::submit(bool dry_run) {
    const auto spec = spec_from_form();
    if (!spec) {
        return std::nullopt;
    }
    std::optional<app::RuleChangeResult> result;
    const bool ok = guarded(status, [&] {
        if (editing_) {
            app::RulePatch patch;
            patch.pattern = spec->pattern;
            patch.category = spec->category;
            patch.field = spec->field;
            patch.match = spec->match;
            patch.min_amount = spec->min_amount;
            patch.clear_min_amount = !spec->min_amount;
            patch.max_amount = spec->max_amount;
            patch.clear_max_amount = !spec->max_amount;
            patch.priority = spec->priority;
            result = service_.update(*editing_, patch, dry_run);
        } else {
            result = service_.add(*spec, dry_run);
        }
    });
    if (!ok) {
        return std::nullopt;
    }
    return result;
}

std::optional<std::size_t> RulesModel::preview() {
    const auto result = submit(true);
    if (!result) {
        return std::nullopt;
    }
    const auto count = result->applied.changes.size();
    status.ok("Saving would re-categorise " + std::to_string(count) + " transaction(s)");
    return count;
}

bool RulesModel::save() {
    const auto result = submit(false);
    if (!result) {
        return false;
    }
    status.ok((editing_ ? "Updated rule #" : "Created rule #") + std::to_string(result->rule.id) +
              "; " + std::to_string(result->applied.changes.size()) +
              " transaction(s) re-categorised");
    editing_.reset();
    reload();
    return true;
}

bool RulesModel::remove_selected() {
    if (rules_.empty()) {
        status.fail("no rule selected");
        return false;
    }
    const auto id = rules_[static_cast<std::size_t>(selected)].id;
    std::optional<app::RuleChangeResult> result;
    if (!guarded(status, [&] { result = service_.remove(id); })) {
        return false;
    }
    status.ok("Deleted rule #" + std::to_string(id) + "; " +
              std::to_string(result->applied.changes.size()) + " transaction(s) re-categorised");
    reload();
    return true;
}

bool RulesModel::toggle_selected() {
    if (rules_.empty()) {
        status.fail("no rule selected");
        return false;
    }
    const auto& rule = rules_[static_cast<std::size_t>(selected)];
    app::RulePatch patch;
    patch.enabled = !rule.enabled;
    std::optional<app::RuleChangeResult> result;
    if (!guarded(status, [&] { result = service_.update(rule.id, patch); })) {
        return false;
    }
    status.ok(std::string(result->rule.enabled ? "Enabled" : "Disabled") + " rule #" +
              std::to_string(result->rule.id) + "; " +
              std::to_string(result->applied.changes.size()) + " transaction(s) re-categorised");
    reload();
    return true;
}

} // namespace finance::tui

// --- ReportsModel ---------------------------------------------------------------------------

namespace finance::tui {

ReportsModel::ReportsModel(storage::Database& db)
    : db_(db), reports_(db), budgets_(db), month_(app::current_month()) {}

void ReportsModel::reload() {
    numbers_ = app::Config(db_).number_format();
    expense_categories_.clear();
    for (const auto& c : app::Ledger(db_).categories()) {
        if (c.kind == core::CategoryKind::Expense) {
            expense_categories_.push_back(c.name);
        }
    }
    std::sort(expense_categories_.begin(), expense_categories_.end(),
              [](const auto& a, const auto& b) { return core::fold_case(a) < core::fold_case(b); });
    overview_.reset();
    trend_.clear();
    guarded(status, [&] {
        overview_ = reports_.month_overview(month_);
        trend_ = reports_.trend(month_, 12);
    });
}

void ReportsModel::previous_month() {
    month_ -= std::chrono::months{1};
    reload();
}

void ReportsModel::set_month(app::Month month) {
    month_ = month;
    reload();
}

void ReportsModel::next_month() {
    month_ += std::chrono::months{1};
    reload();
}

std::string ReportsModel::month_title() const {
    static constexpr const char* kNames[] = {"January",   "February", "March",    "April",
                                             "May",       "June",     "July",     "August",
                                             "September", "October",  "November", "December"};
    return std::string(kNames[static_cast<unsigned>(month_.month()) - 1]) + " " +
           std::to_string(static_cast<int>(month_.year()));
}

std::string ReportsModel::amount(core::Money money) const {
    return core::format_money(money, numbers_);
}

void ReportsModel::start_budget() {
    budget_amount.clear();
    budget_category_index = 0;
    if (!overview_) {
        return;
    }
    // The largest spending category without a budget is the likeliest candidate.
    for (const auto& c : overview_->expenses) {
        const bool budgeted = std::any_of(overview_->budgets.begin(), overview_->budgets.end(),
                                          [&](const auto& b) { return b.category == c.name; });
        const auto it = std::find(expense_categories_.begin(), expense_categories_.end(), c.name);
        if (!budgeted && it != expense_categories_.end()) {
            budget_category_index = static_cast<int>(it - expense_categories_.begin());
            return;
        }
    }
}

bool ReportsModel::save_budget() {
    if (expense_categories_.empty()) {
        status.fail("there are no expense categories");
        return false;
    }
    const auto value = core::parse_money_lenient(core::trim(budget_amount));
    if (!value) {
        status.fail("enter the budget per month, e.g. 400");
        return false;
    }
    const auto& category = expense_categories_[static_cast<std::size_t>(budget_category_index)];
    if (!guarded(status, [&] { budgets_.set(category, *value, month_); })) {
        return false;
    }
    status.ok("Budget for " + category + ": " + amount(*value) + " per month from " +
              app::format_month(month_));
    reload();
    return true;
}

bool ReportsModel::remove_budget() {
    if (expense_categories_.empty()) {
        return false;
    }
    const auto& category = expense_categories_[static_cast<std::size_t>(budget_category_index)];
    bool removed = false;
    if (!guarded(status, [&] { removed = budgets_.remove(category); })) {
        return false;
    }
    if (removed) {
        status.ok("Removed the budget of " + category);
    } else {
        status.fail(category + " has no budget");
    }
    reload();
    return removed;
}

} // namespace finance::tui

// --- RecurringModel ------------------------------------------------------------------------

namespace finance::tui {

namespace {

const std::array<core::Frequency, 4> kFrequencies = {
    core::Frequency::Weekly, core::Frequency::Monthly, core::Frequency::Quarterly,
    core::Frequency::Yearly};

} // namespace

RecurringModel::RecurringModel(storage::Database& db) : db_(db), service_(db), ledger_(db) {}

const std::vector<std::string>& RecurringModel::frequency_choices() {
    static const std::vector<std::string> choices = {"weekly", "monthly", "quarterly", "yearly"};
    return choices;
}

void RecurringModel::set_today(core::Date today) {
    today_ = today;
    reload();
}

core::Date RecurringModel::today() const {
    return today_.value_or(core::today());
}

void RecurringModel::reload() {
    numbers_ = app::Config(db_).number_format();
    categories_ = {"(none)"};
    for (const auto& c : ledger_.categories()) {
        categories_.push_back(c.name);
    }
    std::sort(categories_.begin() + 1, categories_.end(),
              [](const auto& a, const auto& b) { return core::fold_case(a) < core::fold_case(b); });

    payments_.clear();
    candidates_.clear();
    upcoming_lines_.clear();
    std::vector<app::UpcomingPayment> upcoming;
    const auto now = today();
    const auto until = core::Date{std::chrono::sys_days{now} + std::chrono::days{30}};
    guarded(status, [&] {
        service_.sync();
        payments_ = service_.list();
        candidates_ = service_.detect();
        upcoming = service_.upcoming(now, until);
    });

    std::map<core::Id, std::string> names;
    for (const auto& c : ledger_.categories()) {
        names[c.id] = c.name;
    }
    lines_.clear();
    core::Money monthly_in, monthly_out;
    for (const auto& v : payments_) {
        const auto& r = v.recurring;
        std::string flags = r.auto_create ? "auto" : "";
        if (!r.active) {
            flags += flags.empty() ? "paused" : ", paused";
        } else {
            (r.amount.is_negative() ? monthly_out : monthly_in) += v.monthly();
        }
        lines_.push_back(fit("#" + std::to_string(r.id), 5) + fit(r.name, 24) +
                         fit(amount_text(r.amount, numbers_), 12, true) + "  " +
                         fit(std::string(core::to_string(r.frequency)), 10) +
                         fit(core::format_iso_date(r.next_due), 12) + fit(v.category, 18) +
                         fit(std::to_string(v.bookings), 6, true) + "  " + flags);
    }
    for (const auto& c : candidates_) {
        lines_.push_back(
            fit("  +", 5) + fit(c.payee, 24) + fit(amount_text(c.amount, numbers_), 12, true) +
            "  " + fit(std::string(core::to_string(c.frequency)), 10) +
            fit(core::format_iso_date(c.next_due), 12) +
            fit(c.category_id ? names[*c.category_id] : "", 18) +
            fit(std::to_string(c.transaction_ids.size()), 6, true) + "  suggestion: a to add");
    }
    for (const auto& u : upcoming) {
        const auto& r = u.payment.recurring;
        upcoming_lines_.push_back(core::format_iso_date(u.date) + "  " + fit(r.name, 24) +
                                  fit(amount_text(r.amount, numbers_), 12, true) +
                                  (u.overdue ? (r.auto_create ? "  due" : "  overdue") : ""));
    }
    summary_ = std::to_string(payments_.size()) + " recurring, per month " +
               amount_text(monthly_in, numbers_) + " in, " + amount_text(monthly_out, numbers_) +
               " out";
    if (!candidates_.empty()) {
        summary_ += ", " + std::to_string(candidates_.size()) + " suggestion(s)";
    }
    selected = std::clamp(selected, 0, std::max(0, static_cast<int>(lines_.size()) - 1));
}

bool RecurringModel::selected_is_suggestion() const noexcept {
    return selected >= static_cast<int>(payments_.size()) &&
           selected < static_cast<int>(lines_.size());
}

bool RecurringModel::selected_is_paused() const noexcept {
    return selected < static_cast<int>(payments_.size()) &&
           !payments_[static_cast<std::size_t>(selected)].recurring.active;
}

void RecurringModel::start_new() {
    reload();
    editing_.reset();
    name.clear();
    amount.clear();
    frequency_index = 1;
    start = core::format_iso_date(today());
    payee.clear();
    tolerance.clear();
    category_index = 0;
    auto_create = false;
}

bool RecurringModel::start_edit() {
    if (selected >= static_cast<int>(payments_.size())) {
        return false;
    }
    const auto v = payments_[static_cast<std::size_t>(selected)];
    reload();
    const auto& r = v.recurring;
    editing_ = r.id;
    name = r.name;
    amount = amount_text(r.amount, numbers_);
    frequency_index = static_cast<int>(
        std::find(kFrequencies.begin(), kFrequencies.end(), r.frequency) - kFrequencies.begin());
    start = core::format_iso_date(r.anchor);
    payee = r.payee_pattern;
    tolerance = r.tolerance.is_zero() ? "" : amount_text(r.tolerance, numbers_);
    const auto it = std::find(categories_.begin(), categories_.end(), v.category);
    category_index = v.category.empty() || it == categories_.end()
                         ? 0
                         : static_cast<int>(it - categories_.begin());
    auto_create = r.auto_create;
    return true;
}

bool RecurringModel::save() {
    const auto money = core::parse_money_lenient(core::trim(amount));
    if (!money || money->is_zero()) {
        status.fail("enter the amount, negative for payments (e.g. -9,99)");
        return false;
    }
    const auto date = core::parse_iso_date(core::trim(start));
    if (!date) {
        status.fail("enter the first due date as YYYY-MM-DD");
        return false;
    }
    std::optional<core::Money> tol;
    if (!core::trim(tolerance).empty()) {
        tol = core::parse_money_lenient(core::trim(tolerance));
        if (!tol) {
            status.fail("the tolerance must be an amount, e.g. 1,00");
            return false;
        }
    }
    const auto frequency = kFrequencies[static_cast<std::size_t>(frequency_index)];
    const std::string category =
        category_index == 0 ? "" : categories_[static_cast<std::size_t>(category_index)];
    bool ok = false;
    if (editing_) {
        app::RecurringPatch patch;
        patch.name = name;
        patch.amount = *money;
        patch.frequency = frequency;
        patch.start = *date;
        patch.payee_pattern = core::trim(payee).empty() ? name : payee;
        patch.category = category;
        patch.tolerance = tol.value_or(core::Money{});
        patch.auto_create = auto_create;
        ok = guarded(status, [&] { service_.update(*editing_, patch); });
    } else {
        app::RecurringSpec spec;
        spec.name = name;
        spec.amount = *money;
        spec.frequency = frequency;
        spec.start = *date;
        spec.payee_pattern = payee;
        spec.category = category;
        spec.tolerance = tol;
        spec.auto_create = auto_create;
        ok = guarded(status, [&] { service_.add(spec); });
    }
    if (!ok) {
        return false;
    }
    status.ok(std::string(editing_ ? "Saved " : "Added ") + core::normalize_spaces(name));
    reload();
    return true;
}

bool RecurringModel::remove_selected() {
    if (selected >= static_cast<int>(payments_.size())) {
        return false;
    }
    const auto r = payments_[static_cast<std::size_t>(selected)].recurring;
    if (!guarded(status, [&] { service_.remove(r.id); })) {
        return false;
    }
    status.ok("Deleted " + r.name + "; its bookings stay");
    reload();
    return true;
}

bool RecurringModel::toggle_selected() {
    if (selected >= static_cast<int>(payments_.size())) {
        return false;
    }
    const auto r = payments_[static_cast<std::size_t>(selected)].recurring;
    app::RecurringPatch patch;
    patch.active = !r.active;
    if (!guarded(status, [&] { service_.update(r.id, patch); })) {
        return false;
    }
    status.ok(r.name + (r.active ? " paused" : " resumed"));
    reload();
    return true;
}

bool RecurringModel::accept_selected() {
    if (!selected_is_suggestion()) {
        return false;
    }
    const auto candidate = candidates_[static_cast<std::size_t>(selected) - payments_.size()];
    if (!guarded(status, [&] { service_.accept(candidate); })) {
        return false;
    }
    status.ok("Added " + candidate.payee + " (" + std::to_string(candidate.transaction_ids.size()) +
              " bookings linked)");
    reload();
    return true;
}

std::size_t RecurringModel::run_due() {
    std::size_t count = 0;
    guarded(status, [&] { count = service_.run(today()).size(); });
    if (count > 0) {
        status.ok("Booked " + std::to_string(count) + " recurring payment(s) that were due");
    }
    reload();
    return count;
}

} // namespace finance::tui
