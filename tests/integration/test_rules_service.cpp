#include "../support/fixtures.hpp"
#include <finance/app/config.hpp>
#include <finance/app/errors.hpp>
#include <finance/app/importer.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/rules.hpp>
#include <finance/storage/migrations.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>

using namespace finance;
using app::RuleSpec;
using app::UserError;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::MessageMatches;
using core::CategorySource;
using core::Money;

namespace {

constexpr const char* kIban = "DE89370400440532013000";

struct Fixture {
    storage::Database db = [] {
        auto d = storage::Database::open_in_memory();
        storage::migrate(d);
        return d;
    }();
    app::Ledger ledger{db};
    app::ImportService importer{db};
    app::RuleService rules{db};
    app::Config config{db};

    Fixture() { ledger.add_account("Girokonto", kIban); }

    void import_december() {
        REQUIRE(importer.import_bytes(test::read_fixture("sparkasse_2026-12.csv"), "dec.csv", {})
                    .imported == 9);
    }
    core::Transaction by_payee(const std::string& payee) {
        const auto rows = ledger.find_transactions({});
        const auto it =
            std::find_if(rows.begin(), rows.end(), [&](const auto& t) { return t.payee == payee; });
        REQUIRE(it != rows.end());
        return *it;
    }
    std::optional<core::Id> category(const char* name) { return ledger.category(name).id; }
};

RuleSpec spec(std::string pattern, std::string category) {
    RuleSpec s;
    s.pattern = std::move(pattern);
    s.category = std::move(category);
    return s;
}

} // namespace

TEST_CASE("Adding a rule re-categorises existing transactions", "[app][rules]") {
    Fixture f;
    f.import_december();

    const auto added = f.rules.add(spec("hausverwaltung", "Rent"));
    CHECK(added.rule.id > 0);
    REQUIRE(added.applied.changes.size() == 1);
    CHECK(added.applied.changes[0].before.payee == "Hausverwaltung Muster");
    const auto rent = f.by_payee("Hausverwaltung Muster");
    CHECK(rent.category_id == f.category("Rent"));
    CHECK(rent.category_source == CategorySource::Rule);
    CHECK(rent.rule_id == added.rule.id);
    CHECK(f.rules.usage_counts().at(added.rule.id) == 1);
}

TEST_CASE("Rules beat bank categories; manual choices and own transfers beat rules",
          "[app][rules]") {
    Fixture f;
    f.config.set("own-names", "Max Mustermann");
    f.import_december();
    app::TransactionPatch manual;
    manual.category = "Shopping";
    f.ledger.update_transaction(f.by_payee("REWE MARKT GMBH").id, manual);

    // Matches REWE (manual), both bakery rows (bank category Groceries) and nothing else.
    f.rules.add(spec("e", "Dining out")); // deliberately broad
    CHECK(f.by_payee("REWE MARKT GMBH").category_id == f.category("Shopping"));
    CHECK(f.by_payee("B\xC3\xA4"
                     "ckerei Sch\xC3\xA4"
                     "fer")
              .category_id == f.category("Dining out"));
    // "MAX MUSTERMANN" contains an "e", but transfers between own accounts win.
    CHECK(f.by_payee("MAX MUSTERMANN").category_id == f.category("Transfer"));
}

TEST_CASE("Deleting or disabling a rule falls back to the bank category", "[app][rules]") {
    Fixture f;
    f.import_december();
    const auto rule = f.rules.add(spec("rewe", "Shopping")).rule;
    REQUIRE(f.by_payee("REWE MARKT GMBH").category_id == f.category("Shopping"));

    app::RulePatch disable;
    disable.enabled = false;
    CHECK(f.rules.update(rule.id, disable).applied.changes.size() == 1);
    auto rewe = f.by_payee("REWE MARKT GMBH");
    CHECK(rewe.category_id == f.category("Groceries"));
    CHECK(rewe.category_source == CategorySource::Import);
    CHECK_FALSE(rewe.rule_id.has_value());

    app::RulePatch enable;
    enable.enabled = true;
    enable.category = "Dining out";
    f.rules.update(rule.id, enable);
    CHECK(f.by_payee("REWE MARKT GMBH").category_id == f.category("Dining out"));

    CHECK(f.rules.remove(rule.id).applied.changes.size() == 1);
    CHECK(f.by_payee("REWE MARKT GMBH").category_id == f.category("Groceries"));
    CHECK(f.rules.list().empty());
    CHECK_THROWS_AS(f.rules.remove(rule.id), UserError);
}

TEST_CASE("Priorities decide between overlapping rules", "[app][rules]") {
    Fixture f;
    f.import_december();
    f.rules.add(spec("b\xC3\xA4"
                     "ckerei",
                     "Groceries"));
    auto specific = spec("sch\xC3\xA4"
                         "fer",
                         "Dining out");
    specific.priority = 200;
    const auto id = f.rules.add(specific).rule.id;
    const std::string bakery = "B\xC3\xA4"
                               "ckerei Sch\xC3\xA4"
                               "fer";
    CHECK(f.by_payee(bakery).category_id == f.category("Groceries"));

    app::RulePatch first;
    first.priority = 1;
    CHECK(f.rules.update(id, first).applied.changes.size() == 2);
    CHECK(f.by_payee(bakery).category_id == f.category("Dining out"));
    CHECK(f.rules.list().front().id == id); // listed in evaluation order
}

TEST_CASE("Dry runs report changes but save nothing", "[app][rules]") {
    Fixture f;
    f.import_december();
    const auto preview = f.rules.add(spec("rewe", "Shopping"), true);
    CHECK(preview.applied.changes.size() == 1);
    CHECK(f.rules.list().empty());
    CHECK(f.by_payee("REWE MARKT GMBH").category_id == f.category("Groceries"));

    const auto rule = f.rules.add(spec("rewe", "Shopping")).rule;
    CHECK(f.rules.remove(rule.id, true).applied.changes.size() == 1);
    CHECK(f.rules.list().size() == 1);
    CHECK(f.by_payee("REWE MARKT GMBH").category_id == f.category("Shopping"));
}

TEST_CASE("Rules apply during import, to the enriched payee", "[app][rules]") {
    Fixture f;
    f.rules.add(spec("spotify", "Subscriptions"));
    auto miete = spec("miete", "Rent");
    miete.field = core::RuleField::Purpose;
    f.rules.add(miete);

    const auto report =
        f.importer.import_bytes(test::read_fixture("sparkasse_2026-12.csv"), "dec.csv", {});
    CHECK(report.by_rule == 2);
    CHECK(report.unmapped_bank_categories.empty()); // Wohnen row was categorised by a rule
    CHECK(f.by_payee("Spotify AB").category_id == f.category("Subscriptions"));
    CHECK(f.by_payee("Hausverwaltung Muster").category_id == f.category("Rent"));

    // Re-categorisation is not a user edit: undo does not warn about edited rows.
    f.rules.add(spec("rewe", "Shopping"));
    CHECK(f.importer.undo(std::nullopt).edited == 0);
}

TEST_CASE("apply picks up a changed own-names setting", "[app][rules]") {
    Fixture f;
    f.import_december();
    CHECK(f.by_payee("MAX MUSTERMANN").category_id == f.category("Other"));
    f.config.set("own-names", "max mustermann");
    const auto report = f.rules.apply(true);
    CHECK(report.changes.size() == 2);
    CHECK(f.by_payee("MAX MUSTERMANN").category_id == f.category("Other")); // dry run
    CHECK(f.rules.apply().changes.size() == 2);
    CHECK(f.by_payee("MAX MUSTERMANN").category_id == f.category("Transfer"));
    CHECK(f.rules.apply().changes.empty()); // idempotent
}

TEST_CASE("Manual entries and edits use rules", "[app][rules]") {
    Fixture f;
    f.rules.add(spec("netflix", "Subscriptions"));

    app::NewTransaction input;
    input.date = std::chrono::year{2026} / 12 / 1;
    input.amount = Money::from_cents(-1299);
    input.payee = "NETFLIX.COM";
    auto t = f.ledger.add_transaction(input);
    CHECK(t.category_id == f.category("Subscriptions"));
    CHECK(t.category_source == CategorySource::Rule);

    // Changing the payee re-evaluates automatic categories.
    app::TransactionPatch rename;
    rename.payee = "Kino";
    t = f.ledger.update_transaction(t.id, rename);
    CHECK_FALSE(t.category_id.has_value());

    // A manual category sticks through edits; --auto hands it back to the rules.
    app::TransactionPatch manual;
    manual.category = "Entertainment";
    f.ledger.update_transaction(t.id, manual);
    rename.payee = "Netflix";
    t = f.ledger.update_transaction(t.id, rename);
    CHECK(t.category_source == CategorySource::Manual);
    app::TransactionPatch automatic;
    automatic.auto_category = true;
    t = f.ledger.update_transaction(t.id, automatic);
    CHECK(t.category_id == f.category("Subscriptions"));
    CHECK(t.rule_id.has_value());

    automatic.category = "Rent";
    CHECK_THROWS_AS(f.ledger.update_transaction(t.id, automatic), UserError);
}

TEST_CASE("preview, suggest and validation", "[app][rules]") {
    Fixture f;
    f.import_december();

    auto bakery = spec("b\xC3\xA4"
                       "ckerei",
                       "");
    CHECK(f.rules.preview(bakery).size() == 2);
    CHECK(f.rules.preview(bakery, 1).size() == 1);
    CHECK(f.rules.list().empty()); // preview saves nothing

    const auto suggestions = f.rules.suggest();
    REQUIRE(suggestions.size() == 2);                       // the unmapped Wohnen row and the fee
    CHECK(suggestions[0].payee == "Hausverwaltung Muster"); // larger total first
    CHECK(suggestions[0].total == Money::from_cents(-123456));

    CHECK_THROWS_MATCHES(f.rules.add(spec("x", "Nope")), UserError,
                         MessageMatches(ContainsSubstring("no category")));
    CHECK_THROWS_AS(f.rules.add(spec("x", "")), UserError);
    auto bad_regex = spec("(", "Rent");
    bad_regex.match = core::MatchType::Regex;
    CHECK_THROWS_MATCHES(f.rules.add(bad_regex), UserError,
                         MessageMatches(ContainsSubstring("regular expression")));
    auto other_account = spec("x", "Rent");
    other_account.account = "Sparbuch";
    CHECK_THROWS_MATCHES(f.rules.add(other_account), UserError,
                         MessageMatches(ContainsSubstring("no account")));
    CHECK(f.rules.list().empty()); // failed adds leave nothing behind

    const auto rule = f.rules.add(spec("rewe", "Shopping")).rule;
    app::RulePatch conflicting;
    conflicting.account = "Girokonto";
    conflicting.clear_account = true;
    CHECK_THROWS_AS(f.rules.update(rule.id, conflicting), UserError);
}

TEST_CASE("Deleting a category deletes its rules", "[app][rules]") {
    Fixture f;
    f.import_december();
    f.ledger.add_category("Bakery", core::CategoryKind::Expense);
    f.rules.add(spec("b\xC3\xA4"
                     "ckerei",
                     "Bakery"));
    CHECK(f.ledger.remove_category("Bakery") == 2);
    CHECK(f.rules.list().empty());
    // The rows are uncategorised now; the next run restores the bank category.
    CHECK(f.rules.apply().changes.size() == 2);
    CHECK(f.by_payee("B\xC3\xA4"
                     "ckerei Sch\xC3\xA4"
                     "fer")
              .category_id == f.category("Groceries"));
}
