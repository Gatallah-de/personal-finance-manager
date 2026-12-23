#include "../support/fixtures.hpp"
#include <finance/app/config.hpp>
#include <finance/app/errors.hpp>
#include <finance/app/importer.hpp>
#include <finance/app/ledger.hpp>
#include <finance/storage/migrations.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>

using namespace finance;
using app::ImportOptions;
using app::UserError;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::MessageMatches;
using core::Money;
using test::read_fixture;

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
    app::Config config{db};

    app::ImportReport import(const std::string& fixture, ImportOptions options = {}) {
        return importer.import_bytes(read_fixture(fixture), fixture, options);
    }
    std::vector<core::Transaction> all() { return ledger.find_transactions({}); }
    core::Transaction by_payee(const std::string& payee) {
        const auto rows = all();
        const auto it =
            std::find_if(rows.begin(), rows.end(), [&](const auto& t) { return t.payee == payee; });
        REQUIRE(it != rows.end());
        return *it;
    }
    std::optional<core::Id> category(const char* name) { return ledger.category(name).id; }
};

} // namespace

TEST_CASE("Sparkasse import: counts, enrichment, categories", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    f.config.set("own-names", "Max Mustermann; M. Mustermann");

    const auto r = f.import("sparkasse_2026-12.csv");
    CHECK(r.profile.name == "sparkasse"); // detected
    CHECK(r.account.name == "Girokonto"); // found by the file's IBAN
    CHECK(r.rows == 11);
    CHECK(r.imported == 9);
    CHECK(r.pending == 1);
    CHECK(r.zero == 1);
    CHECK(r.duplicates == 0);
    CHECK(r.transfers == 2);
    CHECK(r.by_bank_category == 5);
    CHECK(r.uncategorized == 2);
    CHECK(r.unmapped_bank_categories == std::map<std::string, std::size_t>{{"Wohnen", 1}});
    REQUIRE(r.batch_id.has_value());
    CHECK_FALSE(r.previous_import.has_value());
    CHECK(f.all().size() == 9);

    // PayPal: real merchant as payee, purpose kept.
    const auto spotify = f.by_payee("Spotify AB");
    CHECK(spotify.amount == Money::from_cents(-999));
    CHECK_THAT(spotify.purpose, ContainsSubstring("PP.0000.PP"));
    CHECK(spotify.category_id == f.category("Entertainment"));
    CHECK(spotify.category_source == core::CategorySource::Import);
    CHECK(spotify.bank_category == "Freizeit und Unterhaltung");
    CHECK(spotify.booking_text == "FOLGELASTSCHRIFT");
    CHECK(spotify.import_batch_id == r.batch_id);
    CHECK(spotify.fingerprint.has_value());

    // Own-name transfers in both directions; case and spacing do not matter.
    CHECK(f.by_payee("MAX MUSTERMANN").category_id == f.category("Transfer"));
    CHECK(f.by_payee("Max Mustermann").category_id == f.category("Transfer"));
    CHECK(f.by_payee("Max Mustermann").category_source == core::CategorySource::Rule);

    // Fee row without payee: booking text as payee; "nicht relevant" is ignored.
    const auto fee = f.by_payee("ABSCHLUSS");
    CHECK(fee.amount == Money::from_cents(-495));
    CHECK_FALSE(fee.category_id.has_value());

    // Kategorie mapped onto the defaults: no "Lebensmittel und Drogerie" category created.
    CHECK(f.by_payee("REWE MARKT GMBH").category_id == f.category("Groceries"));
    CHECK_THROWS_AS(f.ledger.category("Lebensmittel und Drogerie"), UserError);
}

TEST_CASE("Built-in Sparkasse category mappings", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    const std::string header =
        "Auftragskonto;Buchungstag;Valutadatum;Buchungstext;Verwendungszweck;Glaeubiger ID;"
        "Mandatsreferenz;Kundenreferenz (End-to-End);Sammlerreferenz;Lastschrift "
        "Ursprungsbetrag;Auslagenersatz Ruecklastschrift;Beguenstigter/Zahlungspflichtiger;"
        "Kontonummer/IBAN;BIC (SWIFT-Code);Betrag;Waehrung;Info;Kategorie\n";
    std::string csv = header;
    int day = 1;
    const auto row = [&](const std::string& payee, const std::string& amount,
                         const std::string& category) {
        const std::string date = "0" + std::to_string(day) + ".12.26"; // days 1-9
        ++day;
        csv += std::string(kIban) + ";" + date + ";" + date + ";LASTSCHRIFT;x;;;;;;;" + payee +
               ";;;" + amount + ";EUR;Umsatz gebucht;" + category + ";\n";
    };
    row("Shop", "-10,00", "Eink\xC3\xA4ufe");
    row("Telco", "-20,00", "Telekommunikation");
    row("DB", "-30,00", "Mobilit\xC3\xA4t");
    row("Pharmacy", "-40,00", "Gesundheit und Wellness");
    row("Insurer", "-50,00", "Absicherung und Vorsorge");
    row("Finanzamt", "-60,00", "Steuern und Geb\xC3\xBChren");
    row("Cash in", "70,00", "Bargeld");
    row("Unknown", "-80,00", "nicht zugeordnet");
    row("Refund", "90,00", "Einkommen");

    const auto r = f.importer.import_bytes(csv, "categories.csv", {});
    CHECK(r.imported == 9);
    CHECK(r.unmapped_bank_categories.empty());
    CHECK(r.by_bank_category == 8);
    CHECK(f.by_payee("Shop").category_id == f.category("Shopping"));
    CHECK(f.by_payee("Telco").category_id == f.category("Phone & Internet"));
    CHECK(f.by_payee("DB").category_id == f.category("Transport"));
    CHECK(f.by_payee("Pharmacy").category_id == f.category("Health"));
    CHECK(f.by_payee("Insurer").category_id == f.category("Insurance"));
    CHECK(f.by_payee("Finanzamt").category_id == f.category("Fees"));
    CHECK(f.by_payee("Cash in").category_id == f.category("Cash deposits"));
    CHECK(f.ledger.category("Cash deposits").kind == core::CategoryKind::Transfer);
    CHECK_FALSE(f.by_payee("Unknown").category_id.has_value());
    CHECK(f.by_payee("Refund").category_id == f.category("Other income"));
}

TEST_CASE("Without own names, transfers fall back to the bank category", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    const auto r = f.import("sparkasse_2026-12.csv");
    CHECK(r.transfers == 0);
    CHECK(r.by_bank_category == 7); // "Sonstiges" -> Other for both transfer rows
    CHECK(f.by_payee("MAX MUSTERMANN").category_id == f.category("Other"));
}

TEST_CASE("Transfers are also recognised by the IBAN of another own account", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    f.ledger.add_account("Kreditkarte", "LU28 0019 4006 4475 0000"); // valid example IBAN
    // A tiny file in a custom format whose counterparty IBAN is the card account's.
    core::ImportProfile p;
    p.name = "simple";
    p.date_format = "%Y-%m-%d";
    p.booking_date = "Date";
    p.amount = "Amount";
    p.payee = "Name";
    p.counterparty_iban = "IBAN";
    p.delimiter = ',';
    p.numbers = core::kPlainNumbers;
    f.importer.add_profile(p);
    const auto r = f.importer.import_bytes(
        "Date,Amount,Name,IBAN\n2026-12-01,-50.00,Card company,LU280019400644750000\n", "x.csv",
        {"simple", "Girokonto", false});
    CHECK(r.transfers == 1);
}

TEST_CASE("Re-importing and overlapping exports never duplicate", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    REQUIRE(f.import("sparkasse_2026-12.csv").imported == 9);

    // Same content, other encoding and line endings: everything is a duplicate.
    const auto again = f.import("sparkasse_2026-12_utf8.csv");
    CHECK(again.imported == 0);
    CHECK(again.duplicates == 9);
    CHECK_FALSE(again.batch_id.has_value()); // no empty batch recorded

    // Byte-identical file: noted as imported before.
    const auto same_file = f.import("sparkasse_2026-12.csv");
    CHECK(same_file.previous_import.has_value());

    // Later export: 5 known rows, the formerly pending row (now booked) and 2 new rows.
    const auto later = f.import("sparkasse_2026-12_later.csv");
    CHECK(later.rows == 8);
    CHECK(later.duplicates == 5);
    CHECK(later.imported == 3);
    CHECK(f.all().size() == 12);

    // The two identical bakery purchases are both kept, exactly once.
    const auto rows = f.all();
    CHECK(std::count_if(rows.begin(), rows.end(), [](const auto& t) {
              return t.payee == "B\xC3\xA4"
                                "ckerei Sch\xC3\xA4"
                                "fer";
          }) == 2);
}

TEST_CASE("Dry run reports but stores nothing", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    const auto r = f.import("sparkasse_2026-12.csv", {"", "", true});
    CHECK(r.dry_run);
    CHECK(r.imported == 9);
    CHECK_FALSE(r.batch_id.has_value());
    CHECK(f.all().empty());
    CHECK(f.importer.batches().empty());
    // Unknown bank categories are not recorded either.
    for (const auto& m : f.importer.bank_category_mappings()) {
        CHECK(m.name != "Wohnen");
    }
}

TEST_CASE("Undo removes exactly one batch", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    const auto first = f.import("sparkasse_2026-12.csv");
    const auto second = f.import("sparkasse_2026-12_later.csv");
    REQUIRE(f.all().size() == 12);

    // Edit one row of the second batch; undo reports it.
    app::TransactionPatch patch;
    patch.notes = "important";
    f.ledger.update_transaction(f.by_payee("dm-drogerie markt").id, patch);

    const auto undone = f.importer.undo(std::nullopt); // most recent
    CHECK(undone.batch.id == *second.batch_id);
    CHECK(undone.removed == 3);
    CHECK(undone.edited == 1);
    CHECK(f.all().size() == 9);

    CHECK(f.importer.undo(*first.batch_id).removed == 9);
    CHECK(f.all().empty());
    CHECK_THROWS_MATCHES(f.importer.undo(std::nullopt), UserError,
                         MessageMatches(ContainsSubstring("no imports")));
    CHECK_THROWS_AS(f.importer.undo(42), UserError);

    // After undo the rows can be imported again.
    CHECK(f.import("sparkasse_2026-12.csv").imported == 9);
}

TEST_CASE("Mapping a bank category updates earlier imports but not manual choices",
          "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    f.import("sparkasse_2026-12.csv");
    f.import("sparkasse_2026-12_later.csv");

    // Wohnen was recorded as unmapped.
    const auto mappings = f.importer.bank_category_mappings();
    CHECK(std::any_of(mappings.begin(), mappings.end(),
                      [](const auto& m) { return m.name == "Wohnen" && m.unmapped(); }));
    CHECK(f.importer.map_bank_category("SPARKASSE", "wohnen", "Rent") == 1);
    CHECK(f.by_payee("Hausverwaltung Muster").category_id == f.category("Rent"));

    // The user re-categorises one grocery row by hand; re-mapping leaves it alone.
    app::TransactionPatch patch;
    patch.category = "Shopping";
    f.ledger.update_transaction(f.by_payee("dm-drogerie markt").id, patch);
    const auto changed =
        f.importer.map_bank_category("sparkasse", "Lebensmittel und Drogerie", "Other");
    CHECK(changed == 3); // REWE + two bakery rows, not dm
    CHECK(f.by_payee("dm-drogerie markt").category_id == f.category("Shopping"));

    CHECK(f.importer.ignore_bank_category("sparkasse", "Lebensmittel und Drogerie") == 3);
    CHECK_FALSE(f.by_payee("REWE MARKT GMBH").category_id.has_value());

    CHECK_THROWS_AS(f.importer.map_bank_category("sparkasse", "X", "Nonexistent"), UserError);
    CHECK_THROWS_AS(f.importer.map_bank_category("nobank", "X", "Rent"), UserError);

    // New imports use the mapping.
    f.importer.map_bank_category("sparkasse", "Wohnen", "Rent");
    CHECK(f.importer.undo(std::nullopt).removed == 3);
    CHECK(f.import("sparkasse_2026-12_later.csv").unmapped_bank_categories.empty());
}

TEST_CASE("Account resolution and safety checks", "[app][import]") {
    Fixture f;
    CHECK_THROWS_MATCHES(f.import("sparkasse_2026-12.csv"), UserError,
                         MessageMatches(ContainsSubstring("DE89370400440532013000")));

    f.ledger.add_account("Other", "GB82 WEST 1234 5698 7654 32");
    CHECK_THROWS_MATCHES(f.import("sparkasse_2026-12.csv", {"", "Other", false}), UserError,
                         MessageMatches(ContainsSubstring("but account 'Other' has IBAN")));
    CHECK_THROWS_AS(f.import("sparkasse_2026-12.csv"), UserError); // no matching account

    f.ledger.add_account("NoIban", "");
    CHECK(f.import("sparkasse_2026-12.csv", {"", "noiban", true}).imported == 9);

    // Files without an IBAN column go to the only account, or need --account.
    Fixture g;
    g.ledger.add_account("ING", "");
    CHECK(g.import("ing_2026-12.csv").imported == 3);
    g.ledger.add_account("DKB", "");
    CHECK_THROWS_MATCHES(g.import("dkb_2026-12.csv"), UserError,
                         MessageMatches(ContainsSubstring("specify the account")));
    CHECK(g.import("dkb_2026-12.csv", {"", "DKB", false}).imported == 3);
}

TEST_CASE("Unreadable rows abort the whole import", "[app][import]") {
    Fixture f;
    f.ledger.add_account("Girokonto", kIban);
    std::string bytes = read_fixture("sparkasse_2026-12_utf8.csv");
    bytes += std::string(kIban) + ";32.12.26;;X;y;;;;;;;Z;;;-1,00;EUR;Umsatz gebucht;;\n";
    CHECK_THROWS_MATCHES(f.importer.import_bytes(bytes, "bad.csv", {}), UserError,
                         MessageMatches(ContainsSubstring("line 13: invalid booking date")));
    CHECK(f.all().empty());
}

TEST_CASE("Profiles: detection, lookup, custom profiles", "[app][import]") {
    Fixture f;
    CHECK(f.importer.detect_profile(read_fixture("ing_2026-12.csv")).name == "ing");
    CHECK(f.importer.detect_profile(read_fixture("dkb_2026-12.csv")).name == "dkb");
    CHECK_THROWS_AS(f.importer.detect_profile("hello;world\n"), UserError);
    CHECK_THROWS_MATCHES(f.importer.profile("nobank"), UserError,
                         MessageMatches(ContainsSubstring("sparkasse")));

    core::ImportProfile p = *core::find_builtin_profile("sparkasse");
    CHECK_THROWS_AS(f.importer.add_profile(p), UserError); // built-in name
    p.name = "my-sparkasse";
    p.label = "copy";
    f.importer.add_profile(p);
    const auto stored = f.importer.profile("MY-SPARKASSE");
    CHECK_FALSE(stored.builtin);
    CHECK(stored.booking_date == "Buchungstag");
    CHECK(stored.numbers.decimal == ',');
    CHECK(stored.pending_marker == "vorgemerkt");
    CHECK_THROWS_AS(f.importer.add_profile(p), UserError); // exists

    // Two profiles with identical columns: detection is ambiguous, --profile decides.
    CHECK_THROWS_MATCHES(f.importer.detect_profile(read_fixture("sparkasse_2026-12.csv")),
                         UserError, MessageMatches(ContainsSubstring("several profiles")));
    f.ledger.add_account("Girokonto", kIban);
    CHECK(f.import("sparkasse_2026-12.csv", {"my-sparkasse", "", true}).imported == 9);

    CHECK_THROWS_AS(f.importer.remove_profile("sparkasse"), UserError);
    f.importer.remove_profile("my-sparkasse");
    CHECK(f.importer.profiles().size() == core::builtin_profiles().size());

    core::ImportProfile invalid;
    invalid.name = "broken";
    CHECK_THROWS_AS(f.importer.add_profile(invalid), UserError);
}

TEST_CASE("Config: known keys only, own names parsed", "[app][config]") {
    Fixture f;
    CHECK(f.config.own_names().empty());
    f.config.set("OWN-NAMES", " Max Mustermann ;; M. Mustermann ;");
    CHECK(f.config.own_names() == std::vector<std::string>{"Max Mustermann", "M. Mustermann"});
    CHECK(f.config.get("own_names").has_value());
    CHECK_THROWS_MATCHES(f.config.set("colour", "blue"), UserError,
                         MessageMatches(ContainsSubstring("own_names")));
    f.config.unset("own-names");
    CHECK_FALSE(f.config.get("own_names").has_value());
}
