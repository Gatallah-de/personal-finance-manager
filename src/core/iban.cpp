#include <finance/core/iban.hpp>
#include <finance/core/text.hpp>

namespace finance::core {

std::string normalize_iban(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c != ' ') {
            out += c;
        }
    }
    return to_upper_ascii(out);
}

bool is_valid_iban(std::string_view iban) {
    if (iban.size() < 15 || iban.size() > 34) {
        return false;
    }
    const auto is_upper = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    if (!is_upper(iban[0]) || !is_upper(iban[1]) || !is_digit(iban[2]) || !is_digit(iban[3])) {
        return false;
    }

    // Move the first four characters to the end, map letters to 10..35, and take the
    // number mod 97 digit by digit. A valid IBAN leaves remainder 1.
    unsigned remainder = 0;
    const auto feed = [&remainder](unsigned value) {
        remainder = (value >= 10 ? (remainder * 100 + value) : (remainder * 10 + value)) % 97;
    };
    for (std::size_t i = 0; i < iban.size(); ++i) {
        const char c = iban[(i + 4) % iban.size()];
        if (is_digit(c)) {
            feed(static_cast<unsigned>(c - '0'));
        } else if (is_upper(c)) {
            feed(static_cast<unsigned>(c - 'A') + 10U);
        } else {
            return false;
        }
    }
    return remainder == 1;
}

} // namespace finance::core
