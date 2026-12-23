#pragma once

#include <finance/storage/database.hpp>

#include <optional>
#include <span>
#include <string_view>

namespace finance::storage {

struct Migration {
    int version;
    std::string_view name;
    std::string_view sql;
};

/// The migrations compiled into this binary (from resources/migrations), oldest first.
std::span<const Migration> builtin_migrations() noexcept;

/// The schema version stored in the database (PRAGMA user_version); 0 for a new database.
int schema_version(Database& db);

/// Applies pending migrations up to `target_version` (default: all), each in its own
/// transaction. Throws if the database was created by a newer version of the program.
void migrate(Database& db, std::optional<int> target_version = std::nullopt);

} // namespace finance::storage
