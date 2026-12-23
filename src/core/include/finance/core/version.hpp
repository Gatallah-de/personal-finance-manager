#pragma once

#include <string_view>

namespace finance::core {

/// Semantic version of this build, e.g. "0.1.0".
std::string_view version() noexcept;

} // namespace finance::core
