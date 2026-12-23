#include <finance/core/date.hpp>
#include <finance/core/text.hpp>

#include <ctime>
#include <format>

namespace finance::core {

namespace {

std::optional<int> parse_digits(std::string_view text) {
    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

} // namespace

std::optional<Date> parse_iso_date(std::string_view text) {
    text = trim(text);
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        return std::nullopt;
    }
    const auto y = parse_digits(text.substr(0, 4));
    const auto m = parse_digits(text.substr(5, 2));
    const auto d = parse_digits(text.substr(8, 2));
    if (!y || !m || !d) {
        return std::nullopt;
    }
    const Date date{std::chrono::year{*y}, std::chrono::month{static_cast<unsigned>(*m)},
                    std::chrono::day{static_cast<unsigned>(*d)}};
    if (!date.ok()) {
        return std::nullopt;
    }
    return date;
}

std::optional<Date> parse_date(std::string_view text, std::string_view format) {
    text = trim(text);
    int y = -1;
    int m = -1;
    int d = -1;
    std::size_t pos = 0;
    // Reads between min_digits and max_digits digits at pos.
    const auto read_number = [&](std::size_t min_digits, std::size_t max_digits) -> int {
        std::size_t count = 0;
        int value = 0;
        while (pos < text.size() && count < max_digits && text[pos] >= '0' && text[pos] <= '9') {
            value = value * 10 + (text[pos] - '0');
            ++pos;
            ++count;
        }
        return count >= min_digits ? value : -1;
    };

    for (std::size_t f = 0; f < format.size(); ++f) {
        if (format[f] == '%' && f + 1 < format.size()) {
            const char spec = format[++f];
            const std::size_t start = pos;
            switch (spec) {
            case 'd':
                d = read_number(1, 2);
                break;
            case 'm':
                m = read_number(1, 2);
                break;
            case 'Y':
                y = pos + 4 <= text.size() ? read_number(4, 4) : -1;
                break;
            case 'y':
                y = read_number(2, 4);
                if (pos - start == 2) {
                    y += 2000;
                } else if (pos - start != 4) {
                    y = -1;
                }
                break;
            default:
                return std::nullopt;
            }
            if ((spec == 'd' && d < 0) || (spec == 'm' && m < 0) ||
                ((spec == 'Y' || spec == 'y') && y < 0)) {
                return std::nullopt;
            }
        } else {
            if (pos >= text.size() || text[pos] != format[f]) {
                return std::nullopt;
            }
            ++pos;
        }
    }
    if (pos != text.size() || y < 0 || m < 0 || d < 0) {
        return std::nullopt;
    }
    const Date date{std::chrono::year{y}, std::chrono::month{static_cast<unsigned>(m)},
                    std::chrono::day{static_cast<unsigned>(d)}};
    if (!date.ok()) {
        return std::nullopt;
    }
    return date;
}

std::string format_iso_date(Date date) {
    return std::format("{:04}-{:02}-{:02}", static_cast<int>(date.year()),
                       static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()));
}

Date today() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    return Date{std::chrono::year{local.tm_year + 1900},
                std::chrono::month{static_cast<unsigned>(local.tm_mon + 1)},
                std::chrono::day{static_cast<unsigned>(local.tm_mday)}};
}

} // namespace finance::core
