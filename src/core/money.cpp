#include <finance/core/money.hpp>
#include <finance/core/text.hpp>

#include <algorithm>

namespace finance::core {

namespace {

// 15 integer digits (just under a quadrillion) keeps every value far from int64 overflow.
constexpr int kMaxIntegerDigits = 15;

bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

} // namespace

std::optional<Money> parse_money(std::string_view text, NumberFormat format) {
    text = trim(text);
    bool negative = false;
    if (!text.empty() && (text.front() == '-' || text.front() == '+')) {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }

    std::int64_t units = 0;
    int integer_digits = 0;
    int group_length = 0;
    bool grouped = false;
    std::size_t i = 0;
    for (; i < text.size(); ++i) {
        const char c = text[i];
        if (is_digit(c)) {
            if (++integer_digits > kMaxIntegerDigits) {
                return std::nullopt;
            }
            units = units * 10 + (c - '0');
            ++group_length;
        } else if (format.thousands != '\0' && c == format.thousands) {
            // First group: 1-3 digits; every later group: exactly 3.
            if (group_length == 0 || group_length > 3 || (grouped && group_length != 3)) {
                return std::nullopt;
            }
            grouped = true;
            group_length = 0;
        } else {
            break;
        }
    }
    if (integer_digits == 0 || (grouped && group_length != 3)) {
        return std::nullopt;
    }

    std::int64_t fraction = 0;
    if (i < text.size()) {
        if (text[i] != format.decimal) {
            return std::nullopt;
        }
        ++i;
        int fraction_digits = 0;
        for (; i < text.size(); ++i) {
            if (!is_digit(text[i]) || ++fraction_digits > 2) {
                return std::nullopt;
            }
            fraction = fraction * 10 + (text[i] - '0');
        }
        if (fraction_digits == 0) {
            return std::nullopt;
        }
        if (fraction_digits == 1) {
            fraction *= 10;
        }
    }

    const std::int64_t cents = units * 100 + fraction;
    return Money::from_cents(negative ? -cents : cents);
}

std::optional<Money> parse_money_lenient(std::string_view text) {
    text = trim(text);
    const auto dots = std::count(text.begin(), text.end(), '.');
    const auto commas = std::count(text.begin(), text.end(), ',');

    if (dots == 0 && commas == 0) {
        return parse_money(text, kPlainNumbers);
    }
    if (dots > 0 && commas > 0) {
        // Both present: whichever comes last is the decimal separator.
        const bool dot_is_decimal = text.rfind('.') > text.rfind(',');
        return parse_money(text, dot_is_decimal ? kEnglishNumbers : kGermanNumbers);
    }

    const char separator = dots > 0 ? '.' : ',';
    const char other = separator == '.' ? ',' : '.';
    if (dots + commas > 1) {
        return parse_money(text, {other, separator}); // "1.234.567": grouping only
    }
    const std::size_t digits_after = text.size() - text.find(separator) - 1;
    if (digits_after == 3) {
        return std::nullopt; // "1.234": thousands or decimals? Refuse to guess.
    }
    return parse_money(text, {separator, '\0'});
}

std::string format_money(Money money, NumberFormat format) {
    const std::int64_t cents = money.cents();
    // Unsigned magnitude, so even INT64_MIN cannot overflow on negation.
    const std::uint64_t magnitude =
        cents < 0 ? 0ULL - static_cast<std::uint64_t>(cents) : static_cast<std::uint64_t>(cents);

    const std::string digits = std::to_string(magnitude / 100);
    std::string out;
    out.reserve(digits.size() + digits.size() / 3 + 4);
    if (cents < 0) {
        out += '-';
    }
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (format.thousands != '\0' && i > 0 && (digits.size() - i) % 3 == 0) {
            out += format.thousands;
        }
        out += digits[i];
    }
    const std::uint64_t fraction = magnitude % 100;
    out += format.decimal;
    out += static_cast<char>('0' + fraction / 10);
    out += static_cast<char>('0' + fraction % 10);
    return out;
}

} // namespace finance::core
