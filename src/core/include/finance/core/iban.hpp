#pragma once

#include <string>
#include <string_view>

namespace finance::core {

/// Removes spaces and upper-cases: "de89 3704 0044 0532 0130 00" -> "DE89370400440532013000".
std::string normalize_iban(std::string_view text);

/// Checks length, character set and the ISO 13616 mod-97 checksum of a normalised IBAN.
bool is_valid_iban(std::string_view normalized);

} // namespace finance::core
