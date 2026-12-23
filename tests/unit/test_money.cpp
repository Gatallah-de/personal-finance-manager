#include <finance/core/money.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>

using finance::core::format_money;
using finance::core::kEnglishNumbers;
using finance::core::kGermanNumbers;
using finance::core::kPlainNumbers;
using finance::core::Money;
using finance::core::parse_money;
using finance::core::parse_money_lenient;

namespace {
std::optional<std::int64_t> cents(const std::optional<Money>& money) {
    if (!money) {
        return std::nullopt;
    }
    return money->cents();
}
} // namespace

TEST_CASE("Money arithmetic is exact", "[core][money]") {
    Money total;
    for (int i = 0; i < 10; ++i) {
        total += Money::from_cents(10); // 0.10 ten times: exactly 1.00, unlike double
    }
    CHECK(total == Money::from_cents(100));
    CHECK((Money::from_cents(250) - Money::from_cents(300)).cents() == -50);
    CHECK((-Money::from_cents(5)).is_negative());
    CHECK(Money::from_cents(1) < Money::from_cents(2));
}

TEST_CASE("parse_money with an explicit format", "[core][money]") {
    CHECK(cents(parse_money("12.50", kPlainNumbers)) == 1250);
    CHECK(cents(parse_money("-12.5", kPlainNumbers)) == -1250);
    CHECK(cents(parse_money("+7", kPlainNumbers)) == 700);
    CHECK(cents(parse_money("  0.01 ", kPlainNumbers)) == 1);
    CHECK(cents(parse_money("-1.234,56", kGermanNumbers)) == -123456);
    CHECK(cents(parse_money("1234,56", kGermanNumbers)) == 123456);
    CHECK(cents(parse_money("1,234,567.89", kEnglishNumbers)) == 123456789);
}

TEST_CASE("parse_money rejects malformed input", "[core][money]") {
    const auto input = GENERATE(as<std::string>{}, "", "-", "abc", "12.", ".50", "1.234", "12.345",
                                "1,2", "12a", "--1", "1 000", "1e5",
                                "1234567890123456"); // 16 integer digits: too large
    CAPTURE(input);
    CHECK_FALSE(parse_money(input, kPlainNumbers).has_value());
}

TEST_CASE("parse_money validates thousands grouping", "[core][money]") {
    CHECK_FALSE(parse_money("1.23,00", kGermanNumbers).has_value());
    CHECK_FALSE(parse_money("1234.567,00", kGermanNumbers).has_value());
    CHECK_FALSE(parse_money(".123,00", kGermanNumbers).has_value());
    CHECK(cents(parse_money("123.456.789", kGermanNumbers)) == 12345678900);
}

TEST_CASE("parse_money_lenient understands both conventions", "[core][money]") {
    CHECK(cents(parse_money_lenient("12")) == 1200);
    CHECK(cents(parse_money_lenient("12.5")) == 1250);
    CHECK(cents(parse_money_lenient("12,50")) == 1250);
    CHECK(cents(parse_money_lenient("-8,99")) == -899);
    CHECK(cents(parse_money_lenient("1.234,56")) == 123456);
    CHECK(cents(parse_money_lenient("1,234.56")) == 123456);
    CHECK(cents(parse_money_lenient("1.234.567")) == 123456700);
}

TEST_CASE("parse_money_lenient refuses to guess ambiguous amounts", "[core][money]") {
    CHECK_FALSE(parse_money_lenient("1.234").has_value());
    CHECK_FALSE(parse_money_lenient("1,234").has_value());
    CHECK_FALSE(parse_money_lenient("12.345").has_value());
}

TEST_CASE("format_money", "[core][money]") {
    CHECK(format_money(Money::from_cents(0)) == "0.00");
    CHECK(format_money(Money::from_cents(5)) == "0.05");
    CHECK(format_money(Money::from_cents(-5)) == "-0.05");
    CHECK(format_money(Money::from_cents(-123456)) == "-1234.56");
    CHECK(format_money(Money::from_cents(-123456), kGermanNumbers) == "-1.234,56");
    CHECK(format_money(Money::from_cents(123456789), kEnglishNumbers) == "1,234,567.89");
    CHECK(format_money(Money::from_cents(100000), kGermanNumbers) == "1.000,00");
    // The extreme value must not overflow when negated.
    CHECK(format_money(Money::from_cents(std::numeric_limits<std::int64_t>::min())) ==
          "-92233720368547758.08");
}

TEST_CASE("format and parse round-trip", "[core][money]") {
    const auto value = GENERATE(as<std::int64_t>{}, 0, 1, -1, 99, -100, 123456, -98765432);
    const Money money = Money::from_cents(value);
    CHECK(parse_money(format_money(money), kPlainNumbers) == money);
    CHECK(parse_money(format_money(money, kGermanNumbers), kGermanNumbers) == money);
}
