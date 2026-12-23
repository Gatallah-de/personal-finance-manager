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

std::string fold_case(std::string_view text) {
    std::string out(text);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto c = static_cast<unsigned char>(out[i]);
        if (c >= 'A' && c <= 'Z') {
            out[i] = static_cast<char>(c - 'A' + 'a');
        } else if (c == 0xC3 && i + 1 < out.size()) {
            // U+00C0..U+00DE are encoded C3 80..C3 9E; lower case is +0x20 (C3 A0..C3 BE),
            // except U+00D7 MULTIPLICATION SIGN (C3 97).
            const auto next = static_cast<unsigned char>(out[i + 1]);
            if (next >= 0x80 && next <= 0x9E && next != 0x97) {
                out[i + 1] = static_cast<char>(next + 0x20);
            }
            ++i;
        }
    }
    return out;
}

std::string normalize_spaces(std::string_view text) {
    text = trim(text);
    std::string out;
    out.reserve(text.size());
    bool in_space = false;
    for (const char c : text) {
        if (c == ' ' || c == '\t') {
            in_space = true;
            continue;
        }
        if (in_space) {
            out += ' ';
            in_space = false;
        }
        out += c;
    }
    return out;
}

std::size_t find_folded(std::string_view text, std::string_view needle) noexcept {
    try {
        return fold_case(text).find(fold_case(needle));
    } catch (...) { // allocation failure
        return std::string_view::npos;
    }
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
