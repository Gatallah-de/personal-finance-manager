#include <finance/core/version.hpp>
#include <finance/tui/app.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

TEST_CASE("placeholder screen shows the version and points to the CLI", "[tui]") {
    using Catch::Matchers::ContainsSubstring;
    const std::string screen = finance::tui::render_placeholder();
    CHECK_THAT(screen, ContainsSubstring(std::string(finance::core::version())));
    CHECK_THAT(screen, ContainsSubstring("finance --help"));
}
