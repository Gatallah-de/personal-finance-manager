#include <finance/core/csv_writer.hpp>
#include <finance/core/date.hpp>
#include <finance/core/iban.hpp>
#include <finance/core/text.hpp>
#include <finance/core/types.hpp>

#include <catch2/catch_test_macros.hpp>

#include <sstream>

using namespace finance::core;
using namespace std::chrono;

TEST_CASE("parse_iso_date accepts only real calendar dates", "[core][date]") {
    CHECK(parse_iso_date("2026-06-01") == year_month_day{2026y, June, 1d});
    CHECK(parse_iso_date(" 2024-02-29 ") == year_month_day{2024y, February, 29d});
    CHECK_FALSE(parse_iso_date("2025-02-29")); // not a leap year
    CHECK_FALSE(parse_iso_date("2026-13-01"));
    CHECK_FALSE(parse_iso_date("2026-6-1"));
    CHECK_FALSE(parse_iso_date("01.06.2026"));
    CHECK_FALSE(parse_iso_date("2026-06-01x"));
    CHECK_FALSE(parse_iso_date(""));
}

TEST_CASE("format_iso_date pads with zeros", "[core][date]") {
    CHECK(format_iso_date(year_month_day{2026y, January, 5d}) == "2026-01-05");
}

TEST_CASE("today is a valid date", "[core][date]") {
    CHECK(today().ok());
}

TEST_CASE("IBAN normalisation and checksum", "[core][iban]") {
    CHECK(normalize_iban("de89 3704 0044 0532 0130 00") == "DE89370400440532013000");
    CHECK(is_valid_iban("DE89370400440532013000"));
    CHECK(is_valid_iban("GB82WEST12345698765432"));
    CHECK_FALSE(is_valid_iban("DE89370400440532013001")); // one digit changed
    CHECK_FALSE(is_valid_iban("DE8937040044"));           // too short
    CHECK_FALSE(is_valid_iban("de89370400440532013000")); // not normalised
}

TEST_CASE("text helpers", "[core][text]") {
    CHECK(trim("  a b \t\n") == "a b");
    CHECK(trim("   ").empty());
    CHECK(to_lower_ascii("ReWe ÄÖ") == "rewe ÄÖ"); // ASCII only, UTF-8 bytes untouched
    CHECK(utf8_width("Bäckerei") == 8);
    CHECK(utf8_truncate("Bäckerei Müller", 8) == "Bäckere…");
    CHECK(utf8_truncate("short", 8) == "short");
    CHECK(utf8_truncate("abc", 0).empty());
}

TEST_CASE("CSV fields are quoted only when needed", "[core][csv]") {
    CHECK(csv_field("plain") == "plain");
    CHECK(csv_field("a,b") == "\"a,b\"");
    CHECK(csv_field("say \"hi\"") == "\"say \"\"hi\"\"\"");
    CHECK(csv_field("line\nbreak") == "\"line\nbreak\"");
    CHECK(csv_field(" padded") == "\" padded\"");
    CHECK(csv_field("a;b", ';') == "\"a;b\"");

    std::ostringstream out;
    write_csv_row(out, {"1", "REWE, Berlin", ""});
    CHECK(out.str() == "1,\"REWE, Berlin\",\n");
}

TEST_CASE("enum string conversions round-trip", "[core][types]") {
    for (const auto kind : {CategoryKind::Expense, CategoryKind::Income, CategoryKind::Transfer}) {
        CHECK(parse_category_kind(to_string(kind)) == kind);
    }
    CHECK(parse_category_kind(" Income ") == CategoryKind::Income);
    CHECK_FALSE(parse_category_kind("salary"));
    for (const auto source : {CategorySource::None, CategorySource::Rule, CategorySource::Manual}) {
        CHECK(parse_category_source(to_string(source)) == source);
    }
}
