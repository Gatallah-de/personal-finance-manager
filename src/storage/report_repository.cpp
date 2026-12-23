#include <finance/core/date.hpp>
#include <finance/storage/report_repository.hpp>

#include <cstdio>
#include <string>

namespace finance::storage {

namespace {

std::string month_text(std::chrono::year_month month) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%04d-%02u", static_cast<int>(month.year()),
                  static_cast<unsigned>(month.month()));
    return buffer;
}

std::chrono::year_month read_month(const std::string& text) {
    const auto date = core::parse_iso_date(text + "-01");
    if (!date) {
        throw DatabaseError("invalid month in database: " + text, 0);
    }
    return date->year() / date->month();
}

} // namespace

void BudgetRepository::set(core::Id category_id, std::chrono::year_month valid_from,
                           core::Money amount) {
    db_.prepare(R"sql(
        INSERT INTO budgets (category_id, amount_cents, valid_from) VALUES (?1, ?2, ?3)
        ON CONFLICT (category_id, valid_from) DO UPDATE SET amount_cents = ?2)sql")
        .bind(1, category_id)
        .bind(2, amount.cents())
        .bind(3, month_text(valid_from))
        .run();
}

std::int64_t BudgetRepository::remove(core::Id category_id) {
    db_.prepare("DELETE FROM budgets WHERE category_id = ?").bind(1, category_id).run();
    return db_.changes();
}

std::vector<Budget> BudgetRepository::list() {
    auto statement = db_.prepare("SELECT id, category_id, amount_cents, valid_from FROM budgets "
                                 "ORDER BY category_id, valid_from");
    std::vector<Budget> result;
    while (statement.step()) {
        result.push_back({statement.column_int64(0), statement.column_int64(1),
                          core::Money::from_cents(statement.column_int64(2)),
                          read_month(statement.column_text(3))});
    }
    return result;
}

std::vector<Budget> BudgetRepository::effective(std::chrono::year_month month) {
    auto statement = db_.prepare(R"sql(
        SELECT b.id, b.category_id, b.amount_cents, b.valid_from
          FROM budgets b
         WHERE b.valid_from = (SELECT max(valid_from) FROM budgets
                                WHERE category_id = b.category_id AND valid_from <= ?1)
         ORDER BY b.category_id)sql");
    statement.bind(1, month_text(month));
    std::vector<Budget> result;
    while (statement.step()) {
        result.push_back({statement.column_int64(0), statement.column_int64(1),
                          core::Money::from_cents(statement.column_int64(2)),
                          read_month(statement.column_text(3))});
    }
    return result;
}

std::vector<MonthCategoryTotal> ReportRepository::totals(const ReportFilter& filter) {
    std::string sql = R"sql(
        SELECT substr(t.booking_date, 1, 7) AS month, t.category_id,
               t.amount_cents < 0 AS negative, sum(t.amount_cents), count(*)
          FROM transactions t
          JOIN accounts a ON a.id = t.account_id
         WHERE t.booking_date >= ?1 AND t.booking_date <= ?2)sql";
    if (!filter.currency.empty()) {
        sql += " AND a.currency = ?3";
    }
    if (filter.account_id) {
        sql += " AND t.account_id = ?4";
    }
    sql += " GROUP BY month, t.category_id, negative ORDER BY month";

    auto statement = db_.prepare(sql);
    statement.bind(1, month_text(filter.from) + "-01").bind(2, month_text(filter.to) + "-31");
    if (!filter.currency.empty()) {
        statement.bind(3, filter.currency);
    }
    if (filter.account_id) {
        statement.bind(4, *filter.account_id);
    }
    std::vector<MonthCategoryTotal> result;
    while (statement.step()) {
        result.push_back({read_month(statement.column_text(0)), statement.column_optional_int64(1),
                          statement.column_int64(2) != 0,
                          core::Money::from_cents(statement.column_int64(3)),
                          statement.column_int64(4)});
    }
    return result;
}

} // namespace finance::storage
