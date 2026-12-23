#include <finance/core/text.hpp>

namespace finance::core {

namespace {

bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Continuation bytes of a multi-byte UTF-8 sequence look like 10xxxxxx.
bool is_continuation(char c) noexcept {
    return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

} // namespace

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::string to_lower_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

std::string to_upper_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::size_t utf8_width(std::string_view text) noexcept {
    std::size_t width = 0;
    for (const char c : text) {
        if (!is_continuation(c)) {
            ++width;
        }
    }
    return width;
}

std::string utf8_truncate(std::string_view text, std::size_t max_width) {
    if (utf8_width(text) <= max_width) {
        return std::string(text);
    }
    if (max_width == 0) {
        return {};
    }
    // Keep max_width - 1 code points, then the ellipsis.
    std::size_t kept = 0;
    std::size_t end = 0;
    for (; end < text.size(); ++end) {
        if (!is_continuation(text[end])) {
            if (kept == max_width - 1) {
                break;
            }
            ++kept;
        }
    }
    return std::string(text.substr(0, end)) + "\xE2\x80\xA6"; // U+2026 HORIZONTAL ELLIPSIS
}

} // namespace finance::core
