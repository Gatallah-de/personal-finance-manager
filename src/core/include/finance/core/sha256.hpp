#pragma once

#include <string>
#include <string_view>

namespace finance::core {

/// SHA-256 of the bytes, as 64 lowercase hex characters (FIPS 180-4).
std::string sha256_hex(std::string_view bytes);

} // namespace finance::core
