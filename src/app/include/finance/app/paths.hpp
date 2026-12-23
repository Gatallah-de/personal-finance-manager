#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace finance::app {

enum class Platform { Windows, Unix };

#ifdef _WIN32
inline constexpr Platform kCurrentPlatform = Platform::Windows;
#else
inline constexpr Platform kCurrentPlatform = Platform::Unix;
#endif

/// Looks up an environment variable; empty values count as unset.
using EnvLookup = std::function<std::optional<std::filesystem::path>(const char* name)>;

/// The process environment (Unicode-safe on Windows).
std::optional<std::filesystem::path> process_env(const char* name);

/// Platform default database location:
///   Windows: %APPDATA%\finance\finance.db
///   Unix:    $XDG_DATA_HOME/finance/finance.db, else ~/.local/share/finance/finance.db
/// Throws UserError if the required variables are missing.
std::filesystem::path default_database_path(const EnvLookup& env = process_env,
                                            Platform platform = kCurrentPlatform);

/// Precedence: explicit path (--db) > FINANCE_DB > platform default.
std::filesystem::path
resolve_database_path(const std::optional<std::filesystem::path>& explicit_path,
                      const EnvLookup& env = process_env, Platform platform = kCurrentPlatform);

/// Converts between UTF-8 strings (CLI arguments, output) and paths without going through
/// the Windows ANSI code page.
std::filesystem::path utf8_to_path(std::string_view utf8);
std::string path_to_utf8(const std::filesystem::path& path);

} // namespace finance::app
