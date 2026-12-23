#pragma once

#include <finance/core/money.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace finance::storage {

struct Budget {
    core::Id id = 0;
    core::Id category_id = 0;
    core::Money amount; // per month, positive
    std::chrono::year_month valid_from{};
};

/// Monthly budgets. A month uses the row with the latest valid_from not after that month, so
/// changing a budget from some month on keeps the history of earlier months.
class BudgetRepository {
public:
    explicit BudgetRepository(Database& db) : db_(db) {}

    /// Inserts or replaces the budget of a category from a month on.
    void set(core::Id category_id, std::chrono::year_month valid_from, core::Money amount);
    /// Deletes every budget row of the category. Returns how many rows were deleted.
    std::int64_t remove(core::Id category_id);
    /// All rows, by category and month.
    [[nodiscard]] std::vector<Budget> list();
    /// The budget in effect in the month, per category.
    [[nodiscard]] std::vector<Budget> effective(std::chrono::year_month month);

private:
    Database& db_;
};

/// Sum of the transactions of one month and category, split by sign.
struct MonthCategoryTotal {
    std::chrono::year_month month{};
    std::optional<core::Id> category_id;
    bool negative = false;
    core::Money total;
    std::int64_t count = 0;
};

struct ReportFilter {
    std::chrono::year_month from{}; // inclusive
    std::chrono::year_month to{};   // inclusive
    std::string currency;           // accounts in this currency only
    std::optional<core::Id> account_id;
};

class ReportRepository {
public:
    explicit ReportRepository(Database& db) : db_(db) {}

    [[nodiscard]] std::vector<MonthCategoryTotal> totals(const ReportFilter& filter);

private:
    Database& db_;
};

} // namespace finance::storage
