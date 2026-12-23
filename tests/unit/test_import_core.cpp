#include "../support/fixtures.hpp"
#include <finance/core/csv_reader.hpp>
#include <finance/core/date.hpp>
#include <finance/core/encoding.hpp>
#include <finance/core/import_profile.hpp>
#include <finance/core/sha256.hpp>
#include <finance/core/statement.hpp>
#include <finance/core/text.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

using namespace finance::core;
using namespace std::chrono;
using finance::test::read_fixture;

namespace {
const ImportProfile& builtin(const char* name) {
    const auto* profile = find_builtin_profile(name);
    REQUIRE(profile != nullptr);
    return *profile;
}
} // namespace

// --- SHA-256 ----------------------------------------------------------------------------

TEST_CASE("sha256 matches FIPS 180-4 test vectors", "[core][sha256]") {
    CHECK(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    // 56 bytes: the padding needs a second block.
    CHECK(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256_hex(std::string(1000, 'a')) ==
          "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
}

// --- Encodings --------------------------------------------------------------------------

TEST_CASE("UTF-8 validation", "[core][encoding]") {
    CHECK(is_valid_utf8("plain ASCII"));
    CHECK(is_valid_utf8("B\xC3\xA4"
                        "ckerei \xE2\x82\xAC"));
    CHECK_FALSE(is_valid_utf8("B\xE4"
                              "ckerei"));       // Windows-1252 ä
    CHECK_FALSE(is_valid_utf8("\xC0\xAF"));     // overlong
    CHECK_FALSE(is_valid_utf8("\xED\xA0\x80")); // surrogate
    CHECK_FALSE(is_valid_utf8("\xE2\x82"));     // truncated
}

TEST_CASE("Windows-1252 to UTF-8", "[core][encoding]") {
    CHECK(windows1252_to_utf8("B\xE4"
                              "cker \x80 \xDF") == "B\xC3\xA4"
                                                   "cker \xE2\x82\xAC \xC3\x9F");
    CHECK(windows1252_to_utf8("\x81") == "\xEF\xBF\xBD"); // undefined byte
}

TEST_CASE("decode_text detects the encoding and strips a BOM", "[core][encoding]") {
    CHECK(decode_text("\xEF\xBB\xBF"
                      "abc",
                      Encoding::Auto) == "abc");
    CHECK(decode_text("M\xC3\xBCller", Encoding::Auto) == "M\xC3\xBCller");
    CHECK(decode_text("M\xFCller", Encoding::Auto) == "M\xC3\xBCller");
    CHECK(decode_text("M\xFCller", Encoding::Windows1252) == "M\xC3\xBCller");
    CHECK_THROWS(decode_text("M\xFCller", Encoding::Utf8));
    CHECK(parse_encoding("CP1252") == Encoding::Windows1252);
    CHECK(parse_encoding("UTF8") == Encoding::Utf8);
    CHECK_FALSE(parse_encoding("ebcdic"));
}

// --- CSV --------------------------------------------------------------------------------

TEST_CASE("CSV: delimiters, quotes, line breaks", "[core][csv]") {
    const auto records =
        parse_csv("a;b;c\r\n\"x;y\";\"say \"\"hi\"\"\";\r\n\n\"multi\nline\";2;3", ';');
    REQUIRE(records.size() == 3);
    CHECK(records[0].fields == std::vector<std::string>{"a", "b", "c"});
    CHECK(records[0].line == 1);
    CHECK(records[1].fields == std::vector<std::string>{"x;y", "say \"hi\"", ""});
    CHECK(records[2].line == 4); // blank line 3 skipped
    CHECK(records[2].fields == std::vector<std::string>{"multi\nline", "2", "3"});
}

TEST_CASE("CSV: quotes inside unquoted fields are literal", "[core][csv]") {
    const auto records = parse_csv("Ihr \"Einkauf\";x\n", ';');
    REQUIRE(records.size() == 1);
    CHECK(records[0].fields[0] == "Ihr \"Einkauf\"");
}

TEST_CASE("CSV: quoting can be disabled; unterminated quotes are errors", "[core][csv]") {
    CHECK(parse_csv("\"a\";b", ';', '\0')[0].fields[0] == "\"a\"");
    CHECK_THROWS_AS(parse_csv("ok\n\"never closed;x\n", ';'), CsvError);
}

// --- Dates and text ---------------------------------------------------------------------

TEST_CASE("parse_date with formats", "[core][date]") {
    CHECK(parse_date("05.12.26", "%d.%m.%y") == 2026y / December / 5d);
    CHECK(parse_date("05.12.2026", "%d.%m.%y") == 2026y / December / 5d); // 4 digits accepted
    CHECK(parse_date("5.1.2026", "%d.%m.%Y") == 2026y / January / 5d);
    CHECK(parse_date("2026-12-05", "%Y-%m-%d") == 2026y / December / 5d);
    CHECK(parse_date("12/05/2026", "%m/%d/%Y") == 2026y / December / 5d);
    CHECK_FALSE(parse_date("31.02.26", "%d.%m.%y"));
    CHECK_FALSE(parse_date("05-12-26", "%d.%m.%y"));
    CHECK_FALSE(parse_date("05.12.26x", "%d.%m.%y"));
    CHECK_FALSE(parse_date("05.12.026", "%d.%m.%y"));
    CHECK_FALSE(parse_date("05.12.26", "%d.%m.%Q"));
}

TEST_CASE("fold_case and normalize_spaces", "[core][text]") {
    CHECK(fold_case("MÜLLER Straße ÀÉÎ") == "müller straße àéî");
    CHECK(fold_case("\xC3\x97") == "\xC3\x97"); // multiplication sign unchanged
    CHECK(normalize_spaces("  MAX \t  MUSTERMANN ") == "MAX MUSTERMANN");
    CHECK(find_folded("PayPal Europe", "PAYPAL") == 0);
    CHECK(find_folded("abc", "x") == std::string_view::npos);
}

// --- Profiles and statements ------------------------------------------------------------

TEST_CASE("built-in profiles are valid", "[core][import]") {
    for (const auto& profile : builtin_profiles()) {
        CAPTURE(profile.name);
        CHECK(validate_profile(profile).empty());
        CHECK(profile.builtin);
    }
    CHECK(builtin("sparkasse").verified);
    CHECK_FALSE(builtin("ing").verified);
    CHECK_FALSE(builtin("dkb").verified);
    CHECK(find_builtin_profile("SPARKASSE") != nullptr);
    CHECK(find_builtin_profile("nope") == nullptr);
}

TEST_CASE("validate_profile reports what is missing", "[core][import]") {
    ImportProfile p;
    p.name = "x";
    CHECK_THAT(validate_profile(p), Catch::Matchers::ContainsSubstring("date"));
    p.booking_date = "Datum";
    CHECK_THAT(validate_profile(p), Catch::Matchers::ContainsSubstring("amount"));
    p.debit = "Soll";
    CHECK_FALSE(validate_profile(p).empty()); // needs credit too
    p.credit = "Haben";
    CHECK_THAT(validate_profile(p), Catch::Matchers::ContainsSubstring("payee"));
    p.purpose = "Text";
    CHECK(validate_profile(p).empty());
}

TEST_CASE("Sparkasse export: all fields mapped", "[core][import][sparkasse]") {
    const std::string text = decode_text(read_fixture("sparkasse_2026-12.csv"), Encoding::Auto);
    const auto parsed = parse_statement(text, builtin("sparkasse"));
    CHECK(parsed.errors.empty());
    CHECK(parsed.header_line == 1);
    REQUIRE(parsed.rows.size() == 11);

    const auto& paypal = parsed.rows[0];
    CHECK(paypal.line == 2);
    CHECK(paypal.booking_date == 2026y / December / 5d);
    CHECK(paypal.amount == Money::from_cents(-999));
    CHECK(paypal.payee == "PayPal Europe S.a.r.l. et Cie S.C.A");
    CHECK(paypal.own_iban == "DE89370400440532013000");
    CHECK(paypal.counterparty_iban == "LU00000000000000000001");
    CHECK(paypal.bank_category == "Freizeit und Unterhaltung");
    CHECK(paypal.booking_text == "FOLGELASTSCHRIFT");
    CHECK_FALSE(paypal.pending);

    CHECK(parsed.rows[2].amount == Money::from_cents(125000));  // "1.250,00"
    CHECK(parsed.rows[4].value_date == 2026y / November / 30d); // differs from booking date
    CHECK(parsed.rows[5].payee == "B\xC3\xA4"
                                  "ckerei Sch\xC3\xA4"
                                  "fer"); // decoded from 1252
    CHECK(parsed.rows[7].amount == Money::from_cents(-123456));
    CHECK(parsed.rows[9].pending);
}

TEST_CASE("Windows-1252 and UTF-8 copies parse identically", "[core][import][sparkasse]") {
    const auto a = parse_statement(
        decode_text(read_fixture("sparkasse_2026-12.csv"), Encoding::Auto), builtin("sparkasse"));
    const auto b =
        parse_statement(decode_text(read_fixture("sparkasse_2026-12_utf8.csv"), Encoding::Auto),
                        builtin("sparkasse"));
    REQUIRE(a.rows.size() == b.rows.size());
    for (std::size_t i = 0; i < a.rows.size(); ++i) {
        CHECK(transaction_fingerprint(a.rows[i], 0) == transaction_fingerprint(b.rows[i], 0));
    }
}

TEST_CASE("ING export: header found after the metadata block", "[core][import][ing]") {
    const std::string text = decode_text(read_fixture("ing_2026-12.csv"), Encoding::Auto);
    const auto parsed = parse_statement(text, builtin("ing"));
    CHECK(parsed.errors.empty());
    CHECK(parsed.header_line == 15);
    REQUIRE(parsed.rows.size() == 3);
    CHECK(parsed.rows[0].payee == "REWE Markt GmbH");
    CHECK(parsed.rows[0].amount == Money::from_cents(-2340)); // "Betrag", not "Saldo"
    CHECK(parsed.rows[1].booking_date == 2026y / December / 13d);
}

TEST_CASE("DKB export: payee depends on direction, pending rows flagged", "[core][import][dkb]") {
    const std::string text = decode_text(read_fixture("dkb_2026-12.csv"), Encoding::Auto);
    const auto parsed = parse_statement(text, builtin("dkb"));
    CHECK(parsed.errors.empty());
    REQUIRE(parsed.rows.size() == 4);
    CHECK(parsed.rows[0].payee == "REWE Markt GmbH");           // outgoing: recipient
    CHECK(parsed.rows[1].payee == "Muster GmbH");               // incoming: payer
    CHECK(parsed.rows[2].amount == Money::from_cents(-100000)); // "-1.000"
    CHECK(parsed.rows[3].pending);
}

TEST_CASE("profile detection scores", "[core][import]") {
    const std::string sparkasse =
        decode_text(read_fixture("sparkasse_2026-12.csv"), Encoding::Auto);
    CHECK(profile_match_score(sparkasse, builtin("sparkasse")) > 0);
    CHECK(profile_match_score(sparkasse, builtin("ing")) == 0);
    CHECK(profile_match_score(sparkasse, builtin("dkb")) == 0);
    CHECK(profile_match_score("not;a;bank\nfile;at;all\n", builtin("sparkasse")) == 0);
    CHECK_THROWS_AS(parse_statement("x;y\n1;2\n", builtin("sparkasse")), StatementFormatError);
}

TEST_CASE("row errors carry line numbers; trailing fields must be empty", "[core][import]") {
    ImportProfile p;
    p.name = "t";
    p.booking_date = "Datum";
    p.amount = "Betrag";
    p.payee = "Name";
    p.date_format = "%Y-%m-%d";
    const auto parsed = parse_statement("Datum;Betrag;Name\n"
                                        "2026-12-01;-1,00;A;\n"      // trailing empty: fine
                                        "2026-13-01;-1,00;B\n"       // bad date
                                        "2026-12-02;abc;C\n"         // bad amount
                                        "2026-12-03;-1,00;D;extra\n" // extra field
                                        "2026-12-04;-2,50\n",        // missing payee: empty
                                        p);
    REQUIRE(parsed.rows.size() == 2);
    CHECK(parsed.rows[1].payee.empty());
    REQUIRE(parsed.errors.size() == 3);
    CHECK(parsed.errors[0].line == 3);
    CHECK_THAT(parsed.errors[0].message, Catch::Matchers::ContainsSubstring("date"));
    CHECK(parsed.errors[1].line == 4);
    CHECK(parsed.errors[2].line == 5);
}

TEST_CASE("debit/credit columns", "[core][import]") {
    ImportProfile p;
    p.name = "t";
    p.booking_date = "Datum";
    p.debit = "Soll";
    p.credit = "Haben";
    p.purpose = "Text";
    p.date_format = "%d.%m.%Y";
    const auto parsed = parse_statement("Datum;Soll;Haben;Text\n"
                                        "01.12.2026;12,50;;out\n"
                                        "02.12.2026;-7,00;;out with sign\n"
                                        "03.12.2026;;100,00;in\n",
                                        p);
    REQUIRE(parsed.rows.size() == 3);
    CHECK(parsed.rows[0].amount == Money::from_cents(-1250));
    CHECK(parsed.rows[1].amount == Money::from_cents(-700));
    CHECK(parsed.rows[2].amount == Money::from_cents(10000));
}

TEST_CASE("fingerprints: stable, normalised, distinguished by occurrence", "[core][import]") {
    StatementRow row;
    row.booking_date = 2026y / December / 9d;
    row.amount = Money::from_cents(-320);
    row.payee = "Bäckerei  Schäfer";
    row.purpose = "Brötchen";
    StatementRow same = row;
    same.payee = "BÄCKEREI SCHÄFER "; // case and spacing do not matter
    CHECK(transaction_fingerprint(row, 0) == transaction_fingerprint(same, 0));
    CHECK(transaction_fingerprint(row, 0) != transaction_fingerprint(row, 1));
    StatementRow other = row;
    other.amount = Money::from_cents(-321);
    CHECK(transaction_fingerprint(row, 0) != transaction_fingerprint(other, 0));
    CHECK(transaction_fingerprint(row, 0).size() == 32);
}

TEST_CASE("PayPal merchant extraction", "[core][import]") {
    CHECK(paypal_merchant("PayPal Europe S.a.r.l. et Cie S.C.A",
                          "1000000000001/PP.0000.PP/. Spotify AB, Ihr Einkauf bei Spotify AB") ==
          "Spotify AB");
    CHECK(paypal_merchant("PAYPAL (EUROPE)", "x, IHR EINKAUF BEI  Some Shop GmbH.") ==
          "Some Shop GmbH");
    CHECK_FALSE(paypal_merchant("REWE", "Ihr Einkauf bei REWE"));  // not PayPal
    CHECK_FALSE(paypal_merchant("PayPal Europe", "Rueckzahlung")); // no merchant named
    CHECK_FALSE(paypal_merchant("PayPal Europe", "Ihr Einkauf bei "));
}
