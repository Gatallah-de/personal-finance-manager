#include <finance/app/errors.hpp>
#include <finance/app/ledger.hpp>
#include <finance/storage/migrations.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace finance;
using namespace std::chrono;
using app::UserError;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::MessageMatches;
using core::Money;

namespace {

struct Fixture {
    storage::Database db = [] {
        auto d = storage::Database::open_in_memory();
        storage::migrate(d);
        return d;
    }();
    app::Ledger ledger{db};

    app::NewTransaction groceries(std::int64_t cents = -1250) {
        app::NewTransaction t;
        t.date = 2026y / June / 3d;
        t.amount = Money::from_cents(cents);
        t.payee = "REWE";
        t.category = "groceries";
        return t;
    }
};

} // namespace

TEST_CASE("accounts: validation and uniqueness", "[app][ledger]") {
    Fixture f;
    const auto giro = f.ledger.add_account("  Girokonto ", "de89 3704 0044 0532 0130 00", "eur");
    CHECK(giro.name == "Girokonto");
    CHECK(giro.iban == "DE89370400440532013000");
    CHECK(giro.currency == "EUR");

    CHECK_THROWS_MATCHES(f.ledger.add_account("girokonto", "", "EUR"), UserError,
                         MessageMatches(ContainsSubstring("already exists")));
    CHECK_THROWS_AS(f.ledger.add_account("  ", "", "EUR"), UserError);
    CHECK_THROWS_MATCHES(f.ledger.add_account("X", "DE00 1234", "EUR"), UserError,
                         MessageMatches(ContainsSubstring("IBAN")));
    CHECK_THROWS_AS(f.ledger.add_account("X", "", "EURO"), UserError);
    CHECK_THROWS_AS(f.ledger.add_account("X", "", "E1R"), UserError);
    CHECK(f.ledger.account("GIROKONTO").id == giro.id);
    CHECK_THROWS_AS(f.ledger.account("nope"), UserError);
}

TEST_CASE("the account may be omitted only when there is exactly one", "[app][ledger]") {
    Fixture f;
    CHECK_THROWS_MATCHES(f.ledger.add_transaction(f.groceries()), UserError,
                         MessageMatches(ContainsSubstring("no accounts")));
    f.ledger.add_account("Giro", "", "EUR");
    CHECK_NOTHROW(f.ledger.add_transaction(f.groceries()));
    f.ledger.add_account("Savings", "", "EUR");
    CHECK_THROWS_MATCHES(f.ledger.add_transaction(f.groceries()), UserError,
                         MessageMatches(ContainsSubstring("specify")));
    auto input = f.groceries();
    input.account = "savings";
    CHECK(f.ledger.add_transaction(input).account_id == f.ledger.account("Savings").id);
}

TEST_CASE("add_transaction validates and marks categories as manual", "[app][ledger]") {
    Fixture f;
    f.ledger.add_account("Giro", "", "EUR");

    const auto t = f.ledger.add_transaction(f.groceries());
    CHECK(t.id > 0);
    CHECK(t.category_source == core::CategorySource::Manual);
    CHECK(t.category_id == f.ledger.category("Groceries").id);

    auto bad = f.groceries(0);
    CHECK_THROWS_AS(f.ledger.add_transaction(bad), UserError);
    bad = f.groceries();
    bad.payee = " ";
    CHECK_THROWS_AS(f.ledger.add_transaction(bad), UserError);
    bad = f.groceries();
    bad.category = "Nonexistent";
    CHECK_THROWS_AS(f.ledger.add_transaction(bad), UserError);
    bad = f.groceries();
    bad.date = 2026y / February / 30d;
    CHECK_THROWS_AS(f.ledger.add_transaction(bad), UserError);

    auto uncategorised = f.groceries();
    uncategorised.category.clear();
    CHECK(f.ledger.add_transaction(uncategorised).category_source == core::CategorySource::None);
}

TEST_CASE("update_transaction applies only the given fields", "[app][ledger]") {
    Fixture f;
    f.ledger.add_account("Giro", "", "EUR");
    const auto t = f.ledger.add_transaction(f.groceries());
    f.ledger.add_account("Cash", "", "EUR");

    app::TransactionPatch patch;
    patch.amount = Money::from_cents(-999);
    patch.notes = "  with receipt ";
    auto updated = f.ledger.update_transaction(t.id, patch);
    CHECK(updated.amount == Money::from_cents(-999));
    CHECK(updated.notes == "with receipt");
    CHECK(updated.payee == "REWE"); // unchanged
    CHECK(f.ledger.transaction(t.id).notes == "with receipt");

    patch = {};
    patch.clear_category = true;
    updated = f.ledger.update_transaction(t.id, patch);
    CHECK_FALSE(updated.category_id.has_value());
    CHECK(updated.category_source == core::CategorySource::None);

    patch = {};
    patch.category = "Dining out";
    patch.account = "cash";
    updated = f.ledger.update_transaction(t.id, patch);
    CHECK(updated.category_id == f.ledger.category("Dining out").id);
    CHECK(updated.account_id == f.ledger.account("Cash").id);

    patch = {};
    patch.category = "Groceries";
    patch.clear_category = true;
    CHECK_THROWS_AS(f.ledger.update_transaction(t.id, patch), UserError);
    patch = {};
    patch.amount = Money{};
    CHECK_THROWS_AS(f.ledger.update_transaction(t.id, patch), UserError);
    CHECK_THROWS_AS(f.ledger.update_transaction(9999, {}), UserError);
}

TEST_CASE("removing transactions, categories and accounts", "[app][ledger]") {
    Fixture f;
    f.ledger.add_account("Giro", "", "EUR");
    const auto t = f.ledger.add_transaction(f.groceries());

    CHECK_THROWS_MATCHES(f.ledger.remove_account("Giro"), UserError,
                         MessageMatches(ContainsSubstring("still has transactions")));
    CHECK(f.ledger.remove_category("Groceries") == 1);
    CHECK_FALSE(f.ledger.transaction(t.id).category_id.has_value());

    CHECK(f.ledger.remove_transaction(t.id).payee == "REWE");
    CHECK_THROWS_AS(f.ledger.transaction(t.id), UserError);
    CHECK_NOTHROW(f.ledger.remove_account("Giro"));
    CHECK(f.ledger.accounts().empty());
}

TEST_CASE("categories: add with kind, reject duplicates", "[app][ledger]") {
    Fixture f;
    const auto c = f.ledger.add_category("Kids", core::CategoryKind::Expense);
    CHECK(c.id > 0);
    CHECK_THROWS_AS(f.ledger.add_category("kids", core::CategoryKind::Income), UserError);
    CHECK_THROWS_AS(f.ledger.add_category("", core::CategoryKind::Income), UserError);
}

TEST_CASE("find_transactions resolves names and validates ranges", "[app][ledger]") {
    Fixture f;
    f.ledger.add_account("Giro", "", "EUR");
    f.ledger.add_transaction(f.groceries());
    auto salary = f.groceries(250000);
    salary.payee = "Employer";
    salary.category = "Salary";
    salary.date = 2026y / June / 1d;
    f.ledger.add_transaction(salary);

    app::TransactionQuery q;
    q.category = "salary";
    CHECK(f.ledger.find_transactions(q).size() == 1);
    q = {};
    q.search = "rewe";
    CHECK(f.ledger.find_transactions(q).size() == 1);
    q = {};
    q.from = 2026y / June / 5d;
    q.to = 2026y / June / 1d;
    CHECK_THROWS_AS(f.ledger.find_transactions(q), UserError);
    q = {};
    q.category = "Salary";
    q.uncategorized_only = true;
    CHECK_THROWS_AS(f.ledger.find_transactions(q), UserError);
    q = {};
    q.account = "unknown";
    CHECK_THROWS_AS(f.ledger.find_transactions(q), UserError);
}
