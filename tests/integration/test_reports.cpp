#include <finance/app/errors.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/reports.hpp>
#include <finance/storage/migrations.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

using namespace finance;
using namespace std::chrono;
using core::Money;

namespace {

Money eur(std::int64_t cents) {
    return Money::from_cents(cents);
}

/// Fixed fixture: November and December 2026 on one EUR account.
struct Fixture {
    storage::Database db = [] {
        auto d = storage::Database::open_in_memory();
        storage::migrate(d);
        return d;
    }();
    app::Ledger ledger{db};
    app::ReportService reports{db};
    app::BudgetService budgets{db};

    Fixture() {
        ledger.add_account("Girokonto", "DE89370400440532013000");
        // November
        add(2026y / November / 1, 250000, "Muster GmbH", "Salary");
        add(2026y / November / 3, -90000, "Vermieter", "Rent");
        add(2026y / November / 10, -12000, "REWE", "Groceries");
        // December
        add(2026y / December / 1, 250000, "Muster GmbH", "Salary");
        add(2026y / December / 2, 5000, "Ebay Kleinanzeigen", "Other income");
        add(2026y / December / 3, -90000, "Vermieter", "Rent");
        add(2026y / December / 5, -20000, "REWE", "Groceries");
        add(2026y / December / 9, -15000, "EDEKA", "Groceries");
        add(2026y / December / 12, 2500, "REWE", "Groceries"); // refund: reduces spending
        add(2026y / December / 14, -4000, "Kino", "Entertainment");
        add(2026y / December / 15, -50000, "Max Mustermann", "Transfer"); // not counted
        add(2026y / December / 20, -1500, "Kiosk", "");                   // uncategorised
        add(2026y / December / 21, 1000, "Unbekannt", "");                // uncategorised in
        // January 2027 is outside every December report.
        add(2027y / January / 2, -7000, "REWE", "Groceries");
    }

    void add(core::Date date, std::int64_t cents, const std::string& payee,
             const std::string& category) {
        app::NewTransaction t;
        t.date = date;
        t.amount = eur(cents);
        t.payee = payee;
        t.category = category;
        ledger.add_transaction(t);
    }
};

app::CategoryTotal find(const std::vector<app::CategoryTotal>& list, const std::string& name) {
    const auto it =
        std::find_if(list.begin(), list.end(), [&](const auto& c) { return c.name == name; });
    REQUIRE(it != list.end());
    return *it;
}

} // namespace

TEST_CASE("reports: months parse strictly", "[reports]") {
    CHECK(app::parse_month("2026-06") == 2026y / June);
    CHECK(app::parse_month(" 2026-12 ") == 2026y / December);
    CHECK_FALSE(app::parse_month("2026-13"));
    CHECK_FALSE(app::parse_month("2026-6"));
    CHECK_FALSE(app::parse_month("06.2026"));
    CHECK_FALSE(app::parse_month(""));
    CHECK(app::format_month(2026y / March) == "2026-03");
}

TEST_CASE("reports: month overview against fixture data", "[reports]") {
    Fixture f;
    const auto o = f.reports.month_overview(2026y / December);

    CHECK(o.currency == "EUR");
    CHECK(o.summary.income == eur(256000));    // salary + other income + uncategorised in
    CHECK(o.summary.expenses == eur(-128000)); // rent, groceries net of refund, kino, kiosk
    CHECK(o.summary.net() == eur(128000));
    CHECK(o.transfers == eur(-50000));
    CHECK(o.uncategorized == 2);

    CHECK(o.previous.income == eur(250000));
    CHECK(o.previous.expenses == eur(-102000));

    REQUIRE(o.expenses.size() == 4);
    CHECK(o.expenses.front().name == "Rent"); // largest spending first
    const auto groceries = find(o.expenses, "Groceries");
    CHECK(groceries.total == eur(-32500));
    CHECK(groceries.previous == eur(-12000));
    CHECK(groceries.count == 3);
    CHECK(groceries.share == 25); // 325 / 1280
    CHECK(find(o.expenses, "Uncategorised").total == eur(-1500));

    // An expense category that ends the month positive gets no share and comes last.
    f.add(2026y / December / 22, 20000, "Max Mustermann", "Entertainment");
    const auto refunded = f.reports.month_overview(2026y / December);
    CHECK(refunded.expenses.back().name == "Entertainment");
    CHECK(refunded.expenses.back().total == eur(16000));
    CHECK(refunded.expenses.back().share == 0);
    int shares = 0;
    for (const auto& c : refunded.expenses) {
        shares += c.share;
    }
    CHECK(shares <= 100);
    CHECK(find(refunded.expenses, "Rent").share == 72); // 900 of 1240 gross spending

    REQUIRE(o.income.size() == 3);
    CHECK(o.income.front().name == "Salary");
    CHECK(find(o.income, "Uncategorised income").total == eur(1000));
}

TEST_CASE("reports: empty month and empty database", "[reports]") {
    Fixture f;
    const auto o = f.reports.month_overview(2025y / January);
    CHECK(o.summary.income.is_zero());
    CHECK(o.summary.expenses.is_zero());
    CHECK(o.expenses.empty());

    auto db = storage::Database::open_in_memory();
    storage::migrate(db);
    app::ReportService empty(db);
    CHECK(empty.month_overview(2026y / June).currency == "EUR");
    CHECK(empty.top_categories(2026y / June, 2026y / June).empty());
}

TEST_CASE("reports: top categories over a period", "[reports]") {
    Fixture f;
    const auto december = f.reports.top_categories(2026y / December, 2026y / December, 2);
    REQUIRE(december.size() == 2);
    CHECK(december[0].name == "Rent");
    CHECK(december[1].name == "Groceries");

    const auto two_months = f.reports.top_categories(2026y / November, 2026y / December, 0);
    CHECK(find(two_months, "Rent").total == eur(-180000));
    CHECK(find(two_months, "Groceries").total == eur(-44500));
    CHECK(find(two_months, "Groceries").count == 4);

    CHECK_THROWS_AS(f.reports.top_categories(2026y / December, 2026y / November), app::UserError);
}

TEST_CASE("reports: 12-month trend fills empty months", "[reports]") {
    Fixture f;
    const auto trend = f.reports.trend(2026y / December, 12);
    REQUIRE(trend.size() == 12);
    CHECK(trend.front().month == 2026y / January);
    CHECK(trend.back().month == 2026y / December);
    CHECK(trend[0].summary.income.is_zero());
    CHECK(trend[10].summary.net() == eur(148000)); // November
    CHECK(trend[11].summary.net() == eur(128000)); // December

    const auto across_year = f.reports.trend(2027y / January, 3);
    REQUIRE(across_year.size() == 3);
    CHECK(across_year.back().summary.expenses == eur(-7000));
    CHECK_THROWS_AS(f.reports.trend(2026y / December, 0), app::UserError);
}

TEST_CASE("reports: scope by account and currency", "[reports]") {
    Fixture f;
    f.ledger.add_account("Kreditkarte", "", "EUR");
    f.ledger.add_account("Savings USD", "", "USD");
    app::NewTransaction t;
    t.account = "Kreditkarte";
    t.date = 2026y / December / 10;
    t.amount = eur(-3000);
    t.payee = "Restaurant";
    t.category = "Dining out";
    f.ledger.add_transaction(t);

    // Two currencies: a report needs a choice.
    CHECK_THROWS_AS(f.reports.month_overview(2026y / December), app::UserError);
    const auto eur_report = f.reports.month_overview(2026y / December, {"", "eur"});
    CHECK(eur_report.summary.expenses == eur(-131000));
    const auto card = f.reports.month_overview(2026y / December, {"Kreditkarte", ""});
    CHECK(card.summary.expenses == eur(-3000));
    CHECK(card.summary.income.is_zero());
    CHECK_THROWS_AS(f.reports.month_overview(2026y / December, {"Nope", ""}), app::UserError);
}

TEST_CASE("budgets: history, thresholds and validation", "[reports][budgets]") {
    Fixture f;
    f.budgets.set("Groceries", eur(40000), 2026y / November);
    f.budgets.set("groceries", eur(30000), 2026y / December); // from December on
    f.budgets.set("Entertainment", eur(5000), 2026y / December);
    f.budgets.set("Rent", eur(100000), 2026y / December);

    // November uses the older amount.
    const auto november = f.reports.budget_status(2026y / November);
    REQUIRE(november.size() == 1);
    CHECK(november[0].budget == eur(40000));
    CHECK(november[0].spent == eur(12000));
    CHECK(november[0].level == app::BudgetLevel::Ok);

    // December: groceries 325/300 exceeded, entertainment 40/50 warning, rent 900/1000 warning.
    const auto december = f.reports.budget_status(2026y / December);
    REQUIRE(december.size() == 3);
    CHECK(december[0].category == "Groceries"); // most used first
    CHECK(december[0].percent == 108);
    CHECK(december[0].level == app::BudgetLevel::Exceeded);
    CHECK(december[0].remaining() == eur(-2500));
    const auto entertainment = std::find_if(december.begin(), december.end(), [](const auto& b) {
        return b.category == "Entertainment";
    });
    REQUIRE(entertainment != december.end());
    CHECK(entertainment->percent == 80);
    CHECK(entertainment->level == app::BudgetLevel::Warning);

    // Later months keep the December amounts.
    CHECK(f.reports.budget_status(2027y / March).size() == 3);
    CHECK(f.reports.budget_warnings(2026y / December).size() == 3);

    // The overview carries the budgets.
    CHECK(f.reports.month_overview(2026y / December).budgets.size() == 3);

    // History is kept per month.
    const auto list = f.budgets.list();
    REQUIRE(list.size() == 4);
    CHECK(list[0].category == "Entertainment");
    CHECK(list[1].category == "Groceries");
    CHECK(list[1].valid_from == 2026y / November);

    // Validation
    CHECK_THROWS_AS(f.budgets.set("Salary", eur(100), 2026y / December), app::UserError);
    CHECK_THROWS_AS(f.budgets.set("Transfer", eur(100), 2026y / December), app::UserError);
    CHECK_THROWS_AS(f.budgets.set("Nope", eur(100), 2026y / December), app::UserError);
    CHECK_THROWS_AS(f.budgets.set("Rent", eur(0), 2026y / December), app::UserError);
    CHECK_THROWS_AS(f.budgets.set("Rent", eur(-5), 2026y / December), app::UserError);

    CHECK(f.budgets.remove("Groceries"));
    CHECK_FALSE(f.budgets.remove("Groceries"));
    CHECK(f.reports.budget_status(2026y / December).size() == 2);

    // Deleting a category deletes its budgets.
    f.ledger.remove_category("Entertainment");
    CHECK(f.reports.budget_status(2026y / December).size() == 1);
}
