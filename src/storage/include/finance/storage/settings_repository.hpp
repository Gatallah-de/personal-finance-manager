#pragma once

#include <finance/storage/database.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace finance::storage {

/// Key/value settings stored in the database.
class SettingsRepository {
public:
    explicit SettingsRepository(Database& db) : db_(db) {}

    [[nodiscard]] std::optional<std::string> get(std::string_view key);
    void set(std::string_view key, std::string_view value);
    void remove(std::string_view key);
    [[nodiscard]] std::map<std::string, std::string> all();

private:
    Database& db_;
};

} // namespace finance::storage
