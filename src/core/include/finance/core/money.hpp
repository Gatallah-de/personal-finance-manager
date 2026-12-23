#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace finance::core {

/// An amount of money as a signed number of cents. Expenses are negative.
/// Floating point is never involved, so sums are exact.
class Money {
public:
    constexpr Money() noexcept = default;

    static constexpr Money from_cents(std::int64_t cents) noexcept { return Money(cents); }

    [[nodiscard]] constexpr std::int64_t cents() const noexcept { return cents_; }
    [[nodiscard]] constexpr bool is_zero() const noexcept { return cents_ == 0; }
    [[nodiscard]] constexpr bool is_negative() const noexcept { return cents_ < 0; }

    constexpr Money operator-() const noexcept { return Money(-cents_); }
    constexpr Money& operator+=(Money other) noexcept {
        cents_ += other.cents_;
        return *this;
    }
    constexpr Money& operator-=(Money other) noexcept {
        cents_ -= other.cents_;
        return *this;
    }
    friend constexpr Money operator+(Money a, Money b) noexcept { return a += b; }
    friend constexpr Money operator-(Money a, Money b) noexcept { return a -= b; }
    friend constexpr auto operator<=>(const Money&, const Money&) noexcept = default;

private:
    constexpr explicit Money(std::int64_t cents) noexcept : cents_(cents) {}
    std::int64_t cents_ = 0;
};

/// Decimal and thousands separators. `thousands == '\0'` means no grouping.
struct NumberFormat {
    char decimal = '.';
    char thousands = '\0';
};

inline constexpr NumberFormat kPlainNumbers{'.', '\0'};  // -1234.56 (CSV, machine output)
inline constexpr NumberFormat kGermanNumbers{',', '.'};  // -1.234,56 (German bank exports)
inline constexpr NumberFormat kEnglishNumbers{'.', ','}; // -1,234.56

/// Strict parser for a known format: optional sign, digits (grouped in threes if the format
/// has a thousands separator), and at most two decimals. Surrounding spaces are ignored.
std::optional<Money> parse_money(std::string_view text, NumberFormat format);

/// Parser for amounts typed by a person. Accepts "12", "12.5", "12,50", "1.234,56",
/// "1,234.56" and "1.234.567". Rejects inputs that are ambiguous, such as "1,234" or "1.234"
/// (one separator followed by exactly three digits), rather than guessing with money.
std::optional<Money> parse_money_lenient(std::string_view text);

/// Formats with exactly two decimals, e.g. "-1234.56" or, with kGermanNumbers, "-1.234,56".
std::string format_money(Money money, NumberFormat format = kPlainNumbers);

} // namespace finance::core
