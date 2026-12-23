#include <finance/core/version.hpp>

namespace finance::core {

std::string_view version() noexcept {
    return FINANCE_VERSION;
}

} // namespace finance::core
