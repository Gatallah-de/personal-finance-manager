#include <finance/app/errors.hpp>
#include <finance/app/paths.hpp>

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>

using namespace finance::app;
namespace fs = std::filesystem;

namespace {

EnvLookup fake_env(std::map<std::string, fs::path> values) {
    return [values = std::move(values)](const char* name) -> std::optional<fs::path> {
        const auto it = values.find(name);
        if (it == values.end()) {
            return std::nullopt;
        }
        return it->second;
    };
}

} // namespace

TEST_CASE("default database path on Windows uses APPDATA", "[app][paths]") {
    const auto env = fake_env({{"APPDATA", fs::path("C:/Users/me/AppData/Roaming")}});
    CHECK(default_database_path(env, Platform::Windows) ==
          fs::path("C:/Users/me/AppData/Roaming") / "finance" / "finance.db");
    CHECK_THROWS_AS(default_database_path(fake_env({}), Platform::Windows), UserError);
}

TEST_CASE("default database path on Unix follows XDG", "[app][paths]") {
    CHECK(default_database_path(fake_env({{"HOME", fs::path("/home/me")}}), Platform::Unix) ==
          fs::path("/home/me/.local/share/finance/finance.db"));
    CHECK(default_database_path(
              fake_env({{"HOME", fs::path("/home/me")}, {"XDG_DATA_HOME", fs::path("/data")}}),
              Platform::Unix) == fs::path("/data/finance/finance.db"));
    // Relative XDG_DATA_HOME must be ignored per the spec.
    CHECK(default_database_path(
              fake_env({{"HOME", fs::path("/home/me")}, {"XDG_DATA_HOME", fs::path("relative")}}),
              Platform::Unix) == fs::path("/home/me/.local/share/finance/finance.db"));
    CHECK_THROWS_AS(default_database_path(fake_env({}), Platform::Unix), UserError);
}

TEST_CASE("database path precedence: --db, then FINANCE_DB, then default", "[app][paths]") {
    const auto env =
        fake_env({{"HOME", fs::path("/home/me")}, {"FINANCE_DB", fs::path("/env.db")}});
    CHECK(resolve_database_path(fs::path("/flag.db"), env, Platform::Unix) == fs::path("/flag.db"));
    CHECK(resolve_database_path(std::nullopt, env, Platform::Unix) == fs::path("/env.db"));
    CHECK(resolve_database_path(std::nullopt, fake_env({{"HOME", fs::path("/home/me")}}),
                                Platform::Unix) ==
          fs::path("/home/me/.local/share/finance/finance.db"));
}

TEST_CASE("UTF-8 path conversion round-trips non-ASCII names", "[app][paths]") {
    const std::string name = "Fin\xC3\xA4nzen/d\xC3\xBC.db"; // "Finänzen/dü.db"
    CHECK(path_to_utf8(utf8_to_path(name)) == name);
}
