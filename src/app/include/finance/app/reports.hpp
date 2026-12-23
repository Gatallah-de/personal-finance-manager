#pragma once

#include <finance/core/money.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/report_repository.hpp>

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::app {

using Month = std::chrono::year_month;

/// Parses "2026-06". Returns nullopt for anything else.
std::optional<Month> parse_month(std::string_view text);
std::string format_month(Month month);
Month current_month();

/// Which transactions a report covers.
struct ReportScope {
    std::string account;  // name; empty = all accounts (of the currency)
    std::string currency; // empty = the only currency in use (EUR if there are no accounts)
};

enum class BudgetLevel { Ok, Warning, Exceeded }; // < 80 %, >= 80 %, >= 100 %

struct BudgetStatus {
    core::Id category_id = 0;
    std::string category;
    core::Money budget; // per month
    core::Money spent;  // positive = money spent (refunds reduce it)
    int percent = 0;    // spent / budget, rounded down
    BudgetLevel level = BudgetLevel::Ok;
    [[nodiscard]] core::Money remaining() const { return budget - spent; }
};

/// Income or spending of one category (or of uncategorised transactions).
struct CategoryTotal {
    std::optional<core::Id> category_id; // none = uncategorised
    std::string name;
    core::Money total;    // signed: income positive, spending negative
    core::Money previous; // the same category in the period before (for comparison)
    std::int64_t count = 0;
    int share = 0; // percent of all income or of all spending
};

struct PeriodSummary {
    core::Money income;   // positive
    core::Money expenses; // negative
    [[nodiscard]] core::Money net() const { return income + expenses; }
};

struct MonthOverview {
    Month month{};
    std::string currency;
    PeriodSummary summary;
    PeriodSummary previous;              // the month before
    std::vector<CategoryTotal> income;   // largest first
    std::vector<CategoryTotal> expenses; // largest spending first
    core::Money transfers;               // net of transfer categories, excluded above
    std::int64_t uncategorized = 0;      // transactions without category
    std::vector<BudgetStatus> budgets;
};

struct MonthTotals {
    Month month{};
    PeriodSummary summary;
};

/// Reports. Classification: categories of kind income count as income and of kind expense as
/// spending, whatever the sign of a single transaction (a refund reduces spending); transfer
/// categories are left out; uncategorised transactions count as income or spending by sign.
class ReportService {
public:
    explicit ReportService(storage::Database& db);

    [[nodiscard]] MonthOverview month_overview(Month month, const ReportScope& scope = {});
    /// Spending by category over the months [from, to], largest first.
    [[nodiscard]] std::vector<CategoryTotal>
    top_categories(Month from, Month to, std::size_t limit = 10, const ReportScope& scope = {});
    /// Income and spending for `months` months ending with `last`, oldest first.
    [[nodiscard]] std::vector<MonthTotals> trend(Month last, int months = 12,
                                                 const ReportScope& scope = {});
    /// Budgets in effect in the month and what was spent against them.
    [[nodiscard]] std::vector<BudgetStatus> budget_status(Month month,
                                                          const ReportScope& scope = {});
    /// The budgets of the month at 80 % or more.
    [[nodiscard]] std::vector<BudgetStatus> budget_warnings(Month month);

    /// The currency a scope resolves to.
    [[nodiscard]] std::string currency(const ReportScope& scope);

private:
    storage::ReportFilter filter(Month from, Month to, const ReportScope& scope);

    storage::Database& db_;
};

struct BudgetEntry {
    std::string category;
    core::Money amount;
    Month valid_from{};
};

class BudgetService {
public:
    explicit BudgetService(storage::Database& db);

    /// Sets the monthly budget of an expense category from `from` on.
    void set(std::string_view category, core::Money amount, Month from);
    /// Removes all budgets of the category; returns false if it had none.
    bool remove(std::string_view category);
    /// Every budget row (with history), by category name and month.
    [[nodiscard]] std::vector<BudgetEntry> list();

private:
    storage::Database& db_;
};

} // namespace finance::app
