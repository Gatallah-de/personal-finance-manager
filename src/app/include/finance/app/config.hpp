#pragma once

#include <finance/core/money.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/settings_repository.hpp>

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace finance::app {

struct SettingInfo {
    std::string_view key;
    std::string_view description;
};

/// The settings users can change with `finance config set`.
std::span<const SettingInfo> known_settings() noexcept;

/// Validated access to user settings. Keys may be written with '-' or '_'.
class Config {
public:
    explicit Config(storage::Database& db) : settings_(db) {}

    [[nodiscard]] std::optional<std::string> get(std::string_view key);
    void set(std::string_view key, std::string_view value);
    void unset(std::string_view key);
    [[nodiscard]] std::map<std::string, std::string> all();

    /// Names that identify the user as payee: transfers to or from them are moves between
    /// the user's own accounts, not income or spending. From the `own_names` setting.
    [[nodiscard]] std::vector<std::string> own_names();

    /// How amounts are displayed (`number_format` setting); German by default.
    [[nodiscard]] core::NumberFormat number_format();

private:
    storage::SettingsRepository settings_;
};

} // namespace finance::app
