#pragma once

#include <finance/storage/database.hpp>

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

/// Applies all pending migrations, each in its own transaction. Throws if the database was
/// created by a newer version of the program.
void migrate(Database& db);

} // namespace finance::storage
