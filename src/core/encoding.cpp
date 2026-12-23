#include <finance/core/encoding.hpp>
#include <finance/core/text.hpp>

#include <array>
#include <cstdint>
#include <stdexcept>

namespace finance::core {

namespace {

constexpr std::string_view kBom = "\xEF\xBB\xBF";

void append_utf8(std::string& out, std::uint32_t code_point) {
    if (code_point < 0x80) {
        out += static_cast<char>(code_point);
    } else if (code_point < 0x800) {
        out += static_cast<char>(0xC0 | (code_point >> 6));
        out += static_cast<char>(0x80 | (code_point & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (code_point >> 12));
        out += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code_point & 0x3F));
    }
}

// Windows-1252 bytes 0x80..0x9F; the rest of 0xA0..0xFF equals Unicode (Latin-1).
// Undefined bytes map to U+FFFD REPLACEMENT CHARACTER.
constexpr std::array<std::uint16_t, 32> kHighControls = {
    0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};

} // namespace

std::string_view to_string(Encoding encoding) noexcept {
    switch (encoding) {
    case Encoding::Auto:
        return "auto";
    case Encoding::Utf8:
        return "utf-8";
    case Encoding::Windows1252:
        return "windows-1252";
    }
    return "auto";
}

std::optional<Encoding> parse_encoding(std::string_view text) {
    const std::string lower = to_lower_ascii(trim(text));
    if (lower == "auto") {
        return Encoding::Auto;
    }
    if (lower == "utf-8" || lower == "utf8") {
        return Encoding::Utf8;
    }
    if (lower == "windows-1252" || lower == "cp1252" || lower == "latin1" ||
        lower == "iso-8859-1" || lower == "iso-8859-15") {
        return Encoding::Windows1252;
    }
    return std::nullopt;
}

bool is_valid_utf8(std::string_view bytes) noexcept {
    std::size_t i = 0;
    while (i < bytes.size()) {
        const auto lead = static_cast<unsigned char>(bytes[i]);
        std::size_t length = 0;
        std::uint32_t code_point = 0;
        std::uint32_t minimum = 0;
        if (lead < 0x80) {
            ++i;
            continue;
        }
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
            code_point = lead & 0x1FU;
            minimum = 0x80;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
            code_point = lead & 0x0FU;
            minimum = 0x800;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
            code_point = lead & 0x07U;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (i + length > bytes.size()) {
            return false;
        }
        for (std::size_t k = 1; k < length; ++k) {
            const auto next = static_cast<unsigned char>(bytes[i + k]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code_point = (code_point << 6) | (next & 0x3FU);
        }
        if (code_point < minimum || code_point > 0x10FFFF ||
            (code_point >= 0xD800 && code_point <= 0xDFFF)) {
            return false;
        }
        i += length;
    }
    return true;
}

std::string windows1252_to_utf8(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size() + bytes.size() / 8);
    for (const char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x80) {
            out += c;
        } else if (byte < 0xA0) {
            append_utf8(out, kHighControls[byte - 0x80U]);
        } else {
            append_utf8(out, byte);
        }
    }
    return out;
}

std::string decode_text(std::string_view bytes, Encoding encoding) {
    const bool has_bom = bytes.starts_with(kBom);
    if (has_bom) {
        bytes.remove_prefix(kBom.size());
    }
    switch (encoding) {
    case Encoding::Utf8:
        if (!is_valid_utf8(bytes)) {
            throw std::runtime_error("the file is not valid UTF-8; try --encoding windows-1252");
        }
        return std::string(bytes);
    case Encoding::Windows1252:
        return windows1252_to_utf8(bytes);
    case Encoding::Auto:
        break;
    }
    if (has_bom || is_valid_utf8(bytes)) {
        return std::string(bytes);
    }
    return windows1252_to_utf8(bytes);
}

} // namespace finance::core
