#include <finance/app/errors.hpp>
#include <finance/app/paths.hpp>

#include <cstdlib>
#include <string>

namespace finance::app {

std::optional<std::filesystem::path> process_env(const char* name) {
#ifdef _WIN32
    // The narrow environment is in the ANSI code page; read the wide one for non-ASCII paths.
    const std::wstring wide_name(name, name + std::char_traits<char>::length(name));
    wchar_t* value = nullptr;
    std::size_t length = 0;
    if (_wdupenv_s(&value, &length, wide_name.c_str()) != 0 || value == nullptr) {
        return std::nullopt;
    }
    std::filesystem::path result(value);
    std::free(value);
#else
    const char* value = std::getenv(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    std::filesystem::path result(value);
#endif
    if (result.empty()) {
        return std::nullopt;
    }
    return result;
}

std::filesystem::path default_database_path(const EnvLookup& env, Platform platform) {
    const std::filesystem::path relative = std::filesystem::path("finance") / "finance.db";
    if (platform == Platform::Windows) {
        if (auto appdata = env("APPDATA")) {
            return *appdata / relative;
        }
        throw UserError("cannot find the data directory (%APPDATA% is not set); use --db PATH");
    }
    // The XDG spec says to ignore relative paths. (has_root_directory rather than is_absolute,
    // which on Unix is the same, so the rule can also be tested on Windows.)
    if (auto xdg = env("XDG_DATA_HOME"); xdg && xdg->has_root_directory()) {
        return *xdg / relative;
    }
    if (auto home = env("HOME")) {
        return *home / ".local" / "share" / relative;
    }
    throw UserError("cannot find the data directory ($HOME is not set); use --db PATH");
}

std::filesystem::path utf8_to_path(std::string_view utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string path_to_utf8(const std::filesystem::path& path) {
    const auto utf8 = path.u8string();
    return std::string(utf8.begin(), utf8.end());
}

std::filesystem::path
resolve_database_path(const std::optional<std::filesystem::path>& explicit_path,
                      const EnvLookup& env, Platform platform) {
    if (explicit_path && !explicit_path->empty()) {
        return *explicit_path;
    }
    if (auto from_env = env("FINANCE_DB")) {
        return *from_env;
    }
    return default_database_path(env, platform);
}

} // namespace finance::app
