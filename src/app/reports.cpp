#include <finance/app/errors.hpp>
#include <finance/app/reports.hpp>
#include <finance/core/date.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

namespace finance::app {

namespace {

constexpr const char* kUncategorizedIncome = "Uncategorised income";
constexpr const char* kUncategorizedSpending = "Uncategorised";

int percent_of(core::Money part, core::Money whole) {
    if (whole.cents() == 0) {
        return 0;
    }
    return static_cast<int>(part.cents() * 100 / whole.cents());
}

/// Category lookup for classification.
struct Categories {
    std::map<core::Id, core::Category> by_id;

    explicit Categories(storage::Database& db) {
        for (auto& c : storage::CategoryRepository(db).list()) {
            by_id.emplace(c.id, c);
        }
    }
    [[nodiscard]] const core::Category* find(const std::optional<core::Id>& id) const {
        if (!id) {
            return nullptr;
        }
        const auto it = by_id.find(*id);
        return it == by_id.end() ? nullptr : &it->second;
    }
};

enum class Kind { Income, Spending, Transfer };

Kind classify(const storage::MonthCategoryTotal& row, const Categories& categories) {
    if (const auto* category = categories.find(row.category_id)) {
        switch (category->kind) {
        case core::CategoryKind::Income:
            return Kind::Income;
        case core::CategoryKind::Expense:
            return Kind::Spending;
        case core::CategoryKind::Transfer:
            return Kind::Transfer;
        }
    }
    return row.negative ? Kind::Spending : Kind::Income;
}

/// Key of a category total: uncategorised income and spending are kept apart.
struct TotalKey {
    std::optional<core::Id> category_id;
    bool spending = false;
    auto operator<=>(const TotalKey&) const = default;
};

struct Aggregate {
    PeriodSummary summary;
    core::Money transfers;
    std::int64_t uncategorized = 0;
    std::map<TotalKey, CategoryTotal> categories;
};

Aggregate aggregate(const std::vector<storage::MonthCategoryTotal>& rows,
                    const Categories& categories) {
    Aggregate result;
    for (const auto& row : rows) {
        const Kind kind = classify(row, categories);
        if (kind == Kind::Transfer) {
            result.transfers += row.total;
            continue;
        }
        if (!row.category_id) {
            result.uncategorized += row.count;
        }
        (kind == Kind::Income ? result.summary.income : result.summary.expenses) += row.total;
        const TotalKey key{row.category_id, kind == Kind::Spending};
        auto& total = result.categories[key];
        total.category_id = row.category_id;
        if (const auto* category = categories.find(row.category_id)) {
            total.name = category->name;
        } else {
            total.name = kind == Kind::Spending ? kUncategorizedSpending : kUncategorizedIncome;
        }
        total.total += row.total;
        total.count += row.count;
    }
    return result;
}

/// Shares relative to the sum of the totals with the list's own sign (spending: negative), so
/// a category that ends the month the other way round (e.g. an expense category holding a
/// refund larger than its purchases) neither pushes other shares past 100 % nor gets one.
void assign_shares(std::vector<CategoryTotal>& list, bool spending) {
    std::int64_t gross = 0;
    for (const auto& c : list) {
        const auto cents = spending ? -c.total.cents() : c.total.cents();
        gross += std::max<std::int64_t>(cents, 0);
    }
    for (auto& c : list) {
        const auto cents = spending ? -c.total.cents() : c.total.cents();
        c.share = cents > 0 && gross > 0 ? static_cast<int>(cents * 100 / gross) : 0;
    }
}

Month previous_month(Month month) {
    return month - std::chrono::months{1};
}

} // namespace

// --- Months -----------------------------------------------------------------------------------

std::optional<Month> parse_month(std::string_view text) {
    const std::string trimmed(core::trim(text));
    if (trimmed.size() != 7 || trimmed[4] != '-') {
        return std::nullopt;
    }
    const auto date = core::parse_iso_date(trimmed + "-01");
    if (!date) {
        return std::nullopt;
    }
    return date->year() / date->month();
}

std::string format_month(Month month) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%04d-%02u", static_cast<int>(month.year()),
                  static_cast<unsigned>(month.month()));
    return buffer;
}

Month current_month() {
    const auto today = core::today();
    return today.year() / today.month();
}

// --- ReportService -----------------------------------------------------------------------------

ReportService::ReportService(storage::Database& db) : db_(db) {}

std::string ReportService::currency(const ReportScope& scope) {
    if (!core::trim(scope.currency).empty()) {
        return core::to_upper_ascii(core::trim(scope.currency));
    }
    storage::AccountRepository accounts(db_);
    if (!core::trim(scope.account).empty()) {
        if (const auto account = accounts.find_by_name(core::trim(scope.account))) {
            return account->currency;
        }
        throw UserError("no account named '" + std::string(core::trim(scope.account)) + "'");
    }
    std::set<std::string> currencies;
    for (const auto& a : accounts.list()) {
        currencies.insert(a.currency);
    }
    if (currencies.size() > 1) {
        std::string names;
        for (const auto& c : currencies) {
            names += (names.empty() ? "" : ", ") + c;
        }
        throw UserError("accounts use several currencies (" + names +
                        "); choose one with --currency");
    }
    return currencies.empty() ? "EUR" : *currencies.begin();
}

storage::ReportFilter ReportService::filter(Month from, Month to, const ReportScope& scope) {
    storage::ReportFilter f;
    f.from = from;
    f.to = to;
    f.currency = currency(scope);
    if (!core::trim(scope.account).empty()) {
        const auto account =
            storage::AccountRepository(db_).find_by_name(core::trim(scope.account));
        if (!account) {
            throw UserError("no account named '" + std::string(core::trim(scope.account)) + "'");
        }
        f.account_id = account->id;
    }
    return f;
}

MonthOverview ReportService::month_overview(Month month, const ReportScope& scope) {
    if (!month.ok()) {
        throw UserError("invalid month");
    }
    const Categories categories(db_);
    storage::ReportRepository reports(db_);
    const auto current = aggregate(reports.totals(filter(month, month, scope)), categories);
    const Month before = previous_month(month);
    const auto previous = aggregate(reports.totals(filter(before, before, scope)), categories);

    MonthOverview overview;
    overview.month = month;
    overview.currency = currency(scope);
    overview.summary = current.summary;
    overview.previous = previous.summary;
    overview.transfers = current.transfers;
    overview.uncategorized = current.uncategorized;

    for (const auto& [key, total] : current.categories) {
        CategoryTotal entry = total;
        if (const auto it = previous.categories.find(key); it != previous.categories.end()) {
            entry.previous = it->second.total;
        }
        (key.spending ? overview.expenses : overview.income).push_back(entry);
    }
    assign_shares(overview.expenses, true);
    assign_shares(overview.income, false);
    std::sort(overview.income.begin(), overview.income.end(),
              [](const auto& a, const auto& b) { return a.total > b.total; });
    std::sort(overview.expenses.begin(), overview.expenses.end(),
              [](const auto& a, const auto& b) { return a.total < b.total; });
    overview.budgets = budget_status(month, scope);
    return overview;
}

std::vector<CategoryTotal> ReportService::top_categories(Month from, Month to, std::size_t limit,
                                                         const ReportScope& scope) {
    if (!from.ok() || !to.ok() || from > to) {
        throw UserError("invalid period");
    }
    const Categories categories(db_);
    const auto result =
        aggregate(storage::ReportRepository(db_).totals(filter(from, to, scope)), categories);
    std::vector<CategoryTotal> top;
    for (const auto& [key, total] : result.categories) {
        if (key.spending && total.total.is_negative()) {
            top.push_back(total);
        }
    }
    assign_shares(top, true);
    std::sort(top.begin(), top.end(),
              [](const auto& a, const auto& b) { return a.total < b.total; });
    if (limit > 0 && top.size() > limit) {
        top.resize(limit);
    }
    return top;
}

std::vector<MonthTotals> ReportService::trend(Month last, int months, const ReportScope& scope) {
    if (!last.ok() || months < 1 || months > 120) {
        throw UserError("the trend covers 1 to 120 months");
    }
    const Month first = last - std::chrono::months{months - 1};
    const Categories categories(db_);
    std::map<Month, std::vector<storage::MonthCategoryTotal>> by_month;
    for (auto& row : storage::ReportRepository(db_).totals(filter(first, last, scope))) {
        by_month[row.month].push_back(row);
    }
    std::vector<MonthTotals> result;
    for (Month m = first; m <= last; m += std::chrono::months{1}) {
        result.push_back({m, aggregate(by_month[m], categories).summary});
    }
    return result;
}

std::vector<BudgetStatus> ReportService::budget_status(Month month, const ReportScope& scope) {
    const Categories categories(db_);
    const auto budgets = storage::BudgetRepository(db_).effective(month);
    if (budgets.empty()) {
        return {};
    }
    const auto spending =
        aggregate(storage::ReportRepository(db_).totals(filter(month, month, scope)), categories);

    std::vector<BudgetStatus> result;
    for (const auto& budget : budgets) {
        BudgetStatus status;
        status.category_id = budget.category_id;
        const auto* category = categories.find(budget.category_id);
        status.category = category ? category->name : "?";
        status.budget = budget.amount;
        if (const auto it = spending.categories.find({budget.category_id, true});
            it != spending.categories.end()) {
            status.spent = core::Money::from_cents(-it->second.total.cents());
        }
        status.percent = percent_of(status.spent, status.budget);
        status.level = status.percent >= 100  ? BudgetLevel::Exceeded
                       : status.percent >= 80 ? BudgetLevel::Warning
                                              : BudgetLevel::Ok;
        result.push_back(status);
    }
    std::sort(result.begin(), result.end(),
              [](const auto& a, const auto& b) { return a.percent > b.percent; });
    return result;
}

std::vector<BudgetStatus> ReportService::budget_warnings(Month month) {
    std::vector<BudgetStatus> warnings;
    // Budgets are per category, whatever the account; with several currencies they are
    // compared against the default currency only if it can be determined.
    ReportScope scope;
    try {
        (void)currency(scope);
    } catch (const UserError&) {
        return warnings;
    }
    for (auto& status : budget_status(month, scope)) {
        if (status.level != BudgetLevel::Ok) {
            warnings.push_back(std::move(status));
        }
    }
    return warnings;
}

// --- BudgetService -----------------------------------------------------------------------------

BudgetService::BudgetService(storage::Database& db) : db_(db) {}

void BudgetService::set(std::string_view category, core::Money amount, Month from) {
    const auto found = storage::CategoryRepository(db_).find_by_name(core::trim(category));
    if (!found) {
        throw UserError("no category named '" + std::string(core::trim(category)) + "'");
    }
    if (found->kind != core::CategoryKind::Expense) {
        throw UserError("budgets are for expense categories; '" + found->name + "' is " +
                        std::string(core::to_string(found->kind)));
    }
    if (amount.is_negative() || amount.is_zero()) {
        throw UserError("the budget must be a positive amount");
    }
    if (!from.ok()) {
        throw UserError("invalid month");
    }
    storage::BudgetRepository(db_).set(found->id, from, amount);
}

bool BudgetService::remove(std::string_view category) {
    const auto found = storage::CategoryRepository(db_).find_by_name(core::trim(category));
    if (!found) {
        throw UserError("no category named '" + std::string(core::trim(category)) + "'");
    }
    return storage::BudgetRepository(db_).remove(found->id) > 0;
}

std::vector<BudgetEntry> BudgetService::list() {
    const Categories categories(db_);
    std::vector<BudgetEntry> result;
    for (const auto& b : storage::BudgetRepository(db_).list()) {
        const auto* category = categories.find(b.category_id);
        result.push_back({category ? category->name : "?", b.amount, b.valid_from});
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        const auto fa = core::fold_case(a.category);
        const auto fb = core::fold_case(b.category);
        return fa != fb ? fa < fb : a.valid_from < b.valid_from;
    });
    return result;
}

} // namespace finance::app
