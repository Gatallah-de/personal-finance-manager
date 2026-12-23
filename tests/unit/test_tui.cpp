#include "../support/fixtures.hpp"
#include <finance/app/importer.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/paths.hpp>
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
}
