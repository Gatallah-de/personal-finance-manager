#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace finance::core {

enum class Encoding {
    Auto, // UTF-8 if the bytes are valid UTF-8 (or start with a BOM), else Windows-1252
    Utf8,
    Windows1252, // what German banks often export; a superset of ISO-8859-1's printable range
};

std::string_view to_string(Encoding encoding) noexcept;
std::optional<Encoding> parse_encoding(std::string_view text);

/// Strict UTF-8 validation (rejects overlong forms, surrogates and values above U+10FFFF).
bool is_valid_utf8(std::string_view bytes) noexcept;

std::string windows1252_to_utf8(std::string_view bytes);

/// Converts file bytes to UTF-8 and removes a UTF-8 byte order mark.
/// Throws std::runtime_error if Utf8 is requested but the bytes are not valid UTF-8.
std::string decode_text(std::string_view bytes, Encoding encoding);

} // namespace finance::core
