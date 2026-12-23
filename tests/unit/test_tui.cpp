#include "../support/fixtures.hpp"
#include <finance/app/importer.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/paths.hpp>
#include <finance/app/recurring.hpp>
#include <finance/app/reports.hpp>
#include <finance/core/date.hpp>
#include <finance/storage/migrations.hpp>
#include <finance/tui/components.hpp>
#include <finance/tui/models.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <string>

using namespace finance;
using Catch::Matchers::ContainsSubstring;
using tui::ImportWizard;
using tui::RulesModel;
using tui::TransactionForm;
using tui::TransactionListModel;

namespace {

struct Fixture {
    storage::Database db = [] {
        auto d = storage::Database::open_in_memory();
        storage::migrate(d);
        return d;
    }();
    app::Ledger ledger{db};

    Fixture() { ledger.add_account("Girokonto", "DE89370400440532013000"); }

    void import_december() {
        app::ImportService importer(db);
        REQUIRE(importer.import_bytes(test::read_fixture("sparkasse_2026-12.csv"), "dec.csv", {})
                    .imported == 9);
    }
};

int index_of(const std::vector<std::string>& list, const std::string& value) {
    const auto it = std::find(list.begin(), list.end(), value);
    REQUIRE(it != list.end());
    return static_cast<int>(it - list.begin());
}

int row_of(const TransactionListModel& model, const std::string& payee) {
    const auto& rows = model.rows();
    const auto it =
        std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.payee == payee; });
    REQUIRE(it != rows.end());
    return static_cast<int>(it - rows.begin());
}

std::string render(const ftxui::Component& component) {
    auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(170), ftxui::Dimension::Fixed(45));
    ftxui::Render(screen, component->Render());
    return screen.ToString();
}

} // namespace

// --- View-models --------------------------------------------------------------------------

TEST_CASE("tui: transaction list filters", "[tui]") {
    Fixture f;
    f.import_december();
    TransactionListModel model(f.db);
    model.reload();
    CHECK(model.rows().size() == 9);
    CHECK(model.lines().size() == 9);
    CHECK_THAT(model.summary(), ContainsSubstring("9 transaction(s)"));
    CHECK(model.rows()[static_cast<std::size_t>(row_of(model, "REWE MARKT"))].category ==
          "Groceries"); // display name, category shown

    model.search = "rewe";
    model.reload();
    CHECK(model.rows().size() == 1);
    model.search.clear();

    model.category_index = 1; // uncategorised
    model.reload();
    CHECK(model.rows().size() == 2);
    model.category_index = index_of(model.category_filter_choices(), "Groceries");
    model.reload();
    CHECK(model.rows().size() == 3);
    model.category_index = 0;

    model.month = "2026-11";
    model.reload();
    CHECK(model.rows().empty());
    model.month = "2026-12";
    model.reload();
    CHECK(model.rows().size() == 9);
    model.month = "Dezember";
    model.reload();
    CHECK(model.status.error);

    CHECK(model.account_choices() == std::vector<std::string>{"All accounts", "Girokonto"});
}

TEST_CASE("tui: quick category actions keep the selection", "[tui]") {
    Fixture f;
    f.import_december();
    TransactionListModel model(f.db);
    model.reload();
    model.selected = row_of(model, "REWE MARKT");
    const auto id = model.selected_id();

    CHECK(model.assign_category("Dining out"));
    CHECK(model.selected_id() == id);
    const auto& row = model.rows()[static_cast<std::size_t>(model.selected)];
    CHECK(row.category == "Dining out");
    CHECK(row.category_hint == "manual");

    CHECK(model.automatic_category());
    CHECK(model.rows()[static_cast<std::size_t>(model.selected)].category == "Groceries");
    CHECK(model.rows()[static_cast<std::size_t>(model.selected)].category_hint == "bank");

    CHECK_FALSE(model.assign_category("Nope"));
    CHECK(model.status.error);

    CHECK(model.remove_selected());
    CHECK(model.rows().size() == 8);
}

TEST_CASE("tui: transaction form adds and edits", "[tui]") {
    Fixture f;
    TransactionForm form(f.db);
    form.start_new();
    CHECK(form.date == core::format_iso_date(core::today()));
    CHECK(form.category_choices().front() == "(automatic)");

    form.amount = "zwoelf";
    form.payee = "Kiosk";
    CHECK_FALSE(form.save());
    CHECK(form.status.error);

    form.amount = "-4,50";
    form.category_index = index_of(form.category_choices(), "Groceries");
    const auto id = form.save();
    REQUIRE(id);
    CHECK(f.ledger.transaction(*id).amount == core::Money::from_cents(-450));
    CHECK(f.ledger.transaction(*id).category_source == core::CategorySource::Manual);

    REQUIRE(form.start_edit(*id));
    CHECK(form.editing());
    CHECK(form.payee == "Kiosk");
    CHECK(form.amount == "-4,50"); // German by default
    CHECK(form.category_choices()[static_cast<std::size_t>(form.category_index)] == "Groceries");
    form.payee = "Kiosk am Eck";
    form.category_index = 0; // back to automatic
    REQUIRE(form.save());
    const auto edited = f.ledger.transaction(*id);
    CHECK(edited.payee == "Kiosk am Eck");
    CHECK(edited.category_source == core::CategorySource::None);

    CHECK_FALSE(form.start_edit(9999));
}

TEST_CASE("tui: import wizard previews before importing", "[tui]") {
    Fixture f;
    ImportWizard wizard(f.db);
    CHECK(wizard.step() == ImportWizard::Step::Choose);
    CHECK_FALSE(wizard.preview()); // no path
    CHECK(wizard.status.error);

    wizard.path = "does-not-exist.csv";
    CHECK_FALSE(wizard.preview());
    CHECK_THAT(wizard.status.text, ContainsSubstring("cannot open"));

    // Drag and drop wraps paths in quotes.
    wizard.path = "\"" + app::path_to_utf8(test::fixture_path("sparkasse_2026-12.csv")) + "\"";
    REQUIRE(wizard.preview());
    CHECK(wizard.step() == ImportWizard::Step::Preview);
    CHECK(wizard.report()->imported == 9);
    CHECK(f.ledger.find_transactions({}).empty()); // nothing saved yet
    CHECK_THAT(wizard.report_lines().front(), ContainsSubstring("sparkasse"));

    REQUIRE(wizard.confirm());
    CHECK(wizard.step() == ImportWizard::Step::Done);
    CHECK(f.ledger.find_transactions({}).size() == 9);
    CHECK_THAT(wizard.status.text, ContainsSubstring("Imported as #1"));

    wizard.back();
    CHECK(wizard.step() == ImportWizard::Step::Choose);
    CHECK_FALSE(wizard.confirm()); // needs a preview first
}

TEST_CASE("tui: rules editor", "[tui]") {
    Fixture f;
    f.import_december();
    RulesModel rules(f.db);
    CHECK(rules.rules().empty());

    rules.start_new();
    rules.pattern = "miete";
    rules.category_index = index_of(rules.category_choices(), "Rent");
    rules.field_index = 2; // purpose
    CHECK(rules.preview() == 1u);
    CHECK(rules.rules().empty()); // preview saves nothing

    rules.priority = "zehn";
    CHECK_FALSE(rules.save());
    rules.priority = "10";
    REQUIRE(rules.save());
    REQUIRE(rules.rules().size() == 1);
    CHECK_THAT(rules.lines().front(), ContainsSubstring("\"miete\""));
    CHECK_THAT(rules.status.text, ContainsSubstring("1 transaction(s) re-categorised"));

    REQUIRE(rules.start_edit());
    CHECK(rules.pattern == "miete");
    CHECK(rules.priority == "10");
    rules.max_amount = "-2000";
    REQUIRE(rules.save());
    CHECK(rules.rules().front().max_amount == core::Money::from_cents(-200000));

    CHECK(rules.toggle_selected());
    CHECK_FALSE(rules.rules().front().enabled);
    CHECK(rules.remove_selected());
    CHECK(rules.rules().empty());
    CHECK_FALSE(rules.remove_selected());
}

// --- Components -----------------------------------------------------------------------------

TEST_CASE("tui: keyboard navigation and dialogs", "[tui]") {
    using ftxui::Event;
    Fixture f;
    f.import_december();
    bool quit = false;
    auto ui = tui::make_app(f.db, [&] { quit = true; });

    auto screen = render(ui);
    CHECK_THAT(screen, ContainsSubstring("1 Transactions"));
    CHECK_THAT(screen, ContainsSubstring("REWE MARKT"));
    CHECK_THAT(screen, ContainsSubstring("9 transaction(s)"));

    // Assign a category through the picker: c, type to filter, Enter.
    ui->OnEvent(Event::Character('c'));
    screen = render(ui);
    CHECK_THAT(screen, ContainsSubstring("type to filter"));
    for (const char c : std::string("dining")) {
        ui->OnEvent(Event::Character(c));
    }
    ui->OnEvent(Event::Return);
    screen = render(ui);
    CHECK_THAT(screen, ContainsSubstring("Set category of #"));
    CHECK_THAT(screen, ContainsSubstring("Dining out"));

    // New transaction dialog opens and closes with Escape.
    ui->OnEvent(Event::Character('n'));
    CHECK_THAT(render(ui), ContainsSubstring("New transaction"));
    ui->OnEvent(Event::Escape);
    CHECK_THAT(render(ui), !ContainsSubstring("New transaction"));

    // Tabs.
    ui->OnEvent(Event::Character('3'));
    CHECK_THAT(render(ui), ContainsSubstring("No rules yet"));
    ui->OnEvent(Event::Character('n'));
    CHECK_THAT(render(ui), ContainsSubstring("New rule"));
    ui->OnEvent(Event::Escape);
    ui->OnEvent(Event::F2);
    CHECK_THAT(render(ui), ContainsSubstring("Nothing is saved until you confirm"));
    ui->OnEvent(Event::F1);

    ui->OnEvent(Event::Character('?'));
    CHECK_THAT(render(ui), ContainsSubstring("switch tab"));
    ui->OnEvent(Event::Escape);

    CHECK_FALSE(quit);
    ui->OnEvent(Event::Character('q'));
    CHECK(quit);
}

TEST_CASE("tui: empty database and list navigation", "[tui]") {
    using ftxui::Event;
    Fixture f;
    auto ui = tui::make_app(f.db, [] {});
    CHECK_THAT(render(ui), ContainsSubstring("No transactions"));
    ui->OnEvent(Event::Character('n')); // the empty list still has the focus
    CHECK_THAT(render(ui), ContainsSubstring("New transaction"));
    ui->OnEvent(Event::Escape);

    f.import_december();
    ui->OnEvent(Event::Character('r'));
    CHECK_THAT(render(ui), ContainsSubstring("9 transaction(s)"));
    ui->OnEvent(Event::End);
    ui->OnEvent(Event::Return); // edit the oldest transaction
    const auto screen = render(ui);
    CHECK_THAT(screen, ContainsSubstring("Edit transaction"));
    CHECK_THAT(screen, ContainsSubstring("2026-12-01") || ContainsSubstring("2026-12-05"));
}

TEST_CASE("tui: reports model and budgets", "[tui][reports]") {
    Fixture f;
    f.import_december();
    tui::ReportsModel model(f.db);
    model.set_month(std::chrono::year{2026} / std::chrono::December);
    CHECK(model.month_title() == "December 2026");
    REQUIRE(model.overview());
    CHECK_FALSE(model.overview()->expenses.empty());
    CHECK(model.trend().size() == 12);
    CHECK(model.trend().back().month == model.month());
    CHECK(model.amount(core::Money::from_cents(-123456)) == "-1.234,56"); // German default

    // The budget dialog preselects the largest spending category without a budget.
    model.start_budget();
    const auto& categories = model.expense_categories();
    REQUIRE_FALSE(categories.empty());
    const std::string suggested = categories[static_cast<std::size_t>(model.budget_category_index)];
    // "Uncategorised" is not a category, so the first real one is suggested.
    const auto& expenses = model.overview()->expenses;
    const auto first_real = std::find_if(expenses.begin(), expenses.end(),
                                         [](const auto& c) { return c.category_id.has_value(); });
    REQUIRE(first_real != expenses.end());
    CHECK(suggested == first_real->name);

    model.budget_amount = "abc";
    CHECK_FALSE(model.save_budget());
    CHECK(model.status.error);
    model.budget_amount = "10";
    CHECK(model.save_budget());
    REQUIRE(model.overview()->budgets.size() == 1);
    CHECK(model.overview()->budgets[0].category == suggested);

    model.start_budget(); // now suggests another category
    CHECK(categories[static_cast<std::size_t>(model.budget_category_index)] != suggested);
    model.budget_category_index = index_of(categories, suggested);
    CHECK(model.remove_budget());
    CHECK(model.overview()->budgets.empty());

    model.previous_month();
    CHECK(model.month_title() == "November 2026");
    CHECK(model.overview()->expenses.empty());
    model.next_month();
    model.next_month();
    CHECK(model.month_title() == "January 2027");
}

TEST_CASE("tui: reports tab keys", "[tui][reports]") {
    using ftxui::Event;
    Fixture f;
    f.import_december();
    auto ui = tui::make_app(f.db, [] {});
    ui->OnEvent(Event::Character('4'));
    auto screen = render(ui);
    CHECK_THAT(screen, ContainsSubstring("4 Reports"));
    CHECK_THAT(screen, ContainsSubstring("Spending by category"));
    CHECK_THAT(screen, ContainsSubstring("12 months"));
    CHECK_THAT(screen, ContainsSubstring("No budgets"));

    const auto month = [] {
        const auto today = core::today();
        return app::Month(today.year() / today.month());
    };
    const auto before = month() - std::chrono::months{1};
    ui->OnEvent(Event::ArrowLeft);
    CHECK_THAT(render(ui), ContainsSubstring(app::format_month(before)));

    ui->OnEvent(Event::Character('b'));
    CHECK_THAT(render(ui), ContainsSubstring("Budget from"));
    ui->OnEvent(Event::Escape);
    CHECK_THAT(render(ui), !ContainsSubstring("Budget from"));
    ui->OnEvent(Event::F4);
    ui->OnEvent(Event::F1);
    CHECK_THAT(render(ui), ContainsSubstring("9 transaction(s)"));
}

TEST_CASE("tui: recurring model", "[tui][recurring]") {
    using namespace std::chrono;
    Fixture f;
    for (const auto& d :
         {2026y / September / 5, 2026y / October / 5, 2026y / November / 5, 2026y / December / 5}) {
        app::NewTransaction t;
        t.date = d;
        t.amount = core::Money::from_cents(-999);
        t.payee = "Spotify AB";
        t.category = "Entertainment";
        f.ledger.add_transaction(t);
    }
    tui::RecurringModel model(f.db);
    model.set_today(2026y / December / 23);
    REQUIRE(model.payment_count() == 0);
    REQUIRE(model.suggestion_count() == 1);
    CHECK_THAT(model.lines()[0], ContainsSubstring("Spotify"));
    CHECK(model.selected_is_suggestion());
    CHECK_FALSE(model.start_edit()); // a suggestion is added, not edited

    REQUIRE(model.accept_selected());
    CHECK(model.payment_count() == 1);
    CHECK(model.suggestion_count() == 0);
    CHECK_THAT(model.summary(), ContainsSubstring("-9,99 out"));
    CHECK_THAT(model.upcoming_lines().at(0), ContainsSubstring("2027-01-05"));

    model.start_new();
    model.name = "Miete";
    model.amount = "x";
    CHECK_FALSE(model.save());
    CHECK(model.status.error);
    model.amount = "-900";
    model.start = "2027-01-01";
    model.category_index = index_of(model.category_choices(), "Rent");
    REQUIRE(model.save());
    REQUIRE(model.payment_count() == 2);
    CHECK_THAT(model.upcoming_lines().at(0), ContainsSubstring("Miete"));

    // Edit: the form is filled from the selected payment.
    model.selected = 0; // by next due: Miete (2027-01-01) first
    REQUIRE(model.start_edit());
    CHECK(model.name == "Miete");
    CHECK(model.amount == "-900,00");
    CHECK(model.category_choices()[static_cast<std::size_t>(model.category_index)] == "Rent");
    model.frequency_index = 2; // quarterly
    REQUIRE(model.save());
    CHECK_THAT(model.lines()[0], ContainsSubstring("quarterly"));

    REQUIRE(model.toggle_selected());
    CHECK(model.selected_is_paused());
    CHECK_THAT(model.lines()[0], ContainsSubstring("paused"));
    REQUIRE(model.remove_selected());
    CHECK(model.payment_count() == 1);

    // Auto-create books what is due.
    model.start_new();
    model.name = "Sparplan";
    model.amount = "-100";
    model.start = "2026-12-01";
    model.auto_create = true;
    REQUIRE(model.save());
    CHECK(model.run_due() == 1);
    CHECK_THAT(model.status.text, ContainsSubstring("Booked 1"));
    CHECK(model.run_due() == 0);
}

TEST_CASE("tui: recurring tab keys", "[tui][recurring]") {
    using ftxui::Event;
    Fixture f;
    auto ui = tui::make_app(f.db, [] {});
    ui->OnEvent(Event::Character('5'));
    auto screen = render(ui);
    CHECK_THAT(screen, ContainsSubstring("5 Recurring"));
    CHECK_THAT(screen, ContainsSubstring("No recurring payments"));
    CHECK_THAT(screen, ContainsSubstring("Next 30 days"));
    ui->OnEvent(Event::Character('n'));
    CHECK_THAT(render(ui), ContainsSubstring("New recurring payment"));
    for (const char c : std::string("Netflix")) {
        ui->OnEvent(Event::Character(c));
    }
    ui->OnEvent(Event::Escape);
    CHECK_THAT(render(ui), !ContainsSubstring("New recurring payment"));
    ui->OnEvent(Event::F5);
    ui->OnEvent(Event::F1);
    CHECK_THAT(render(ui), ContainsSubstring("1 Transactions"));
}

// Hidden (run with: finance_tests "[.screens]" -s): prints the screens for a visual check.
TEST_CASE("tui: print screens", "[.screens]") {
    using ftxui::Event;
    Fixture f;
    f.import_december();
    auto ui = tui::make_app(f.db, [] {});
    const auto show = [&](const char* title) {
        auto screen =
            ftxui::Screen::Create(ftxui::Dimension::Fixed(130), ftxui::Dimension::Fixed(24));
        ftxui::Render(screen, ui->Render());
        WARN(std::string(title) + "\n" + screen.ToString());
    };
    show("transactions");
    ui->OnEvent(Event::Character('c'));
    show("category picker");
    ui->OnEvent(Event::Escape);
    ui->OnEvent(Event::Character('e'));
    show("edit");
    ui->OnEvent(Event::Escape);
    ui->OnEvent(Event::Character('2'));
    show("import");
    ui->OnEvent(Event::F3);
    ui->OnEvent(Event::Character('n'));
    show("new rule");
    ui->OnEvent(Event::Escape);
    ui->OnEvent(Event::F4);
    // Shows the current month; the fixture data is from December 2026.
    show("reports");
    ui->OnEvent(Event::F5);
    show("recurring");
}

// Hidden (run with: finance_tests "[.screenshot]"): writes the README screenshots as ANSI text
// (docs/screenshot-*.ansi in the working directory); tools/ansi2svg.py turns them into SVG.
// All data is invented.
TEST_CASE("tui: README screenshots", "[.screenshot]") {
    using namespace std::chrono;
    using ftxui::Event;
    Fixture f;
    std::uint32_t seed = 42;
    const auto random = [&seed](int low, int high) {
        seed = seed * 1664525U + 1013904223U;
        return low + static_cast<int>((seed >> 8) % static_cast<std::uint32_t>(high - low + 1));
    };
    const auto add = [&](core::Date date, std::int64_t cents, const char* payee,
                         const char* category) {
        app::NewTransaction t;
        t.date = date;
        t.amount = core::Money::from_cents(cents);
        t.payee = payee;
        t.category = category;
        f.ledger.add_transaction(t);
    };
    const char* grocers[] = {"REWE Markt", "EDEKA", "ALDI SUED", "Bäckerei Schäfer"};
    const char* restaurants[] = {"Pizzeria Roma", "Café Central", "Sushi Bar"};
    for (unsigned m = 1; m <= 12; ++m) {
        const auto ym = 2026y / month{m};
        const auto day = [&](unsigned d) { return core::Date{ym / std::chrono::day{d}}; };
        add(day(1), -115000, "Hausverwaltung Muster", "Rent");
        add(day(3), -5800, "Deutsche Bahn", "Transport");
        add(day(5), -1099, "Spotify", "Subscriptions");
        add(day(12), -1399, "Netflix", "Subscriptions");
        add(day(15), -8500, "Stadtwerke", "Utilities");
        add(day(28), 320000, "Muster GmbH", "Salary");
        for (unsigned d = 2; d <= 27; d += 3) {
            add(day(d), -random(1500, 9000), grocers[random(0, 3)], "Groceries");
        }
        for (int i = 0; i < 3; ++i) {
            add(day(static_cast<unsigned>(random(1, 28))), -random(1800, 5500),
                restaurants[random(0, 2)], "Dining out");
        }
        for (int i = 0; i < random(1, 3); ++i) {
            add(day(static_cast<unsigned>(random(1, 28))), -random(2000, 14000), "Amazon",
                "Shopping");
        }
    }
    add(2026y / March / 1, -31200, "HUK-Coburg", "Insurance");
    add(2026y / December / 18, -24900, "Elektro Markt", "Shopping");
    app::BudgetService budgets(f.db);
    budgets.set("Groceries", core::Money::from_cents(45000), 2026y / January);
    budgets.set("Dining out", core::Money::from_cents(12000), 2026y / January);
    budgets.set("Shopping", core::Money::from_cents(25000), 2026y / January);
    app::RecurringService recurring(f.db);
    for (const auto& c : recurring.detect()) {
        if (c.payee != "Netflix") { // leave one as a suggestion
            recurring.accept(c);
        }
    }

    auto ui = tui::make_app(f.db, [] {});
    const auto save = [&](const char* name) {
        auto screen =
            ftxui::Screen::Create(ftxui::Dimension::Fixed(118), ftxui::Dimension::Fixed(38));
        ftxui::Render(screen, ui->Render());
        std::ofstream out(std::string("docs/screenshot-") + name + ".ansi", std::ios::binary);
        REQUIRE(out);
        out << screen.ToString();
    };
    // Reports for December 2026, whatever today's date is.
    ui->OnEvent(Event::Character('4'));
    const auto today = core::today();
    int delta = (static_cast<int>(today.year()) - 2026) * 12 +
                static_cast<int>(static_cast<unsigned>(today.month())) - 12;
    for (; delta > 0; --delta) {
        ui->OnEvent(Event::ArrowLeft);
    }
    for (; delta < 0; ++delta) {
        ui->OnEvent(Event::ArrowRight);
    }
    save("reports");
    ui->OnEvent(Event::Character('5'));
    save("recurring");
    ui->OnEvent(Event::Character('1'));
    save("transactions");
}
