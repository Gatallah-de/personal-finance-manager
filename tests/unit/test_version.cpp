#include <finance/core/version.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

TEST_CASE("version is a MAJOR.MINOR.PATCH string", "[core]") {
    using Catch::Matchers::Matches;
    CHECK_THAT(std::string(finance::core::version()), Matches(R"(\d+\.\d+\.\d+)"));
}
