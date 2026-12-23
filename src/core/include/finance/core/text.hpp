#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace finance::core {

/// Removes leading and trailing ASCII whitespace.
std::string_view trim(std::string_view text) noexcept;

std::string to_lower_ascii(std::string_view text);
std::string to_upper_ascii(std::string_view text);

/// Case-folds for comparisons: ASCII and the Latin-1 letters used in German and other western
/// European names (Ä -> ä, É -> é, ...). Byte length is preserved, so positions found in the
/// folded string are valid in the original.
std::string fold_case(std::string_view text);

/// Trims and collapses runs of spaces and tabs into one space.
std::string normalize_spaces(std::string_view text);

/// Case-insensitive (fold_case) substring search; returns the byte position in `text`.
std::size_t find_folded(std::string_view text, std::string_view needle) noexcept;

/// Number of code points in a UTF-8 string: the column width for typical
/// (non-CJK, non-emoji) text such as payee names with umlauts.
std::size_t utf8_width(std::string_view text) noexcept;

/// Shortens UTF-8 text to at most `max_width` code points, ending with "…" if cut.
/// Never splits a multi-byte character.
std::string utf8_truncate(std::string_view text, std::size_t max_width);

} // namespace finance::core
