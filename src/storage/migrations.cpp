#include "migration_list.hpp"
#include <finance/storage/migrations.hpp>

#include <string>

namespace finance::storage {

std::span<const Migration> builtin_migrations() noexcept {
    return {detail::kMigrations, detail::kMigrationCount};
}

int schema_version(Database& db) {
    auto statement = db.prepare("PRAGMA user_version");
    statement.step();
    return static_cast<int>(statement.column_int64(0));
}

void migrate(Database& db, std::optional<int> target_version) {
    const auto migrations = builtin_migrations();
    const int latest = migrations.empty() ? 0 : migrations.back().version;
    const int current = schema_version(db);
    if (current > latest) {
        throw DatabaseError("the database uses schema version " + std::to_string(current) +
                                ", but this version of finance only knows up to " +
                                std::to_string(latest) + "; please upgrade finance",
                            0);
    }
    for (const auto& migration : migrations) {
        if (migration.version <= current) {
            continue;
        }
        if (target_version && migration.version > *target_version) {
            break;
        }
        TransactionGuard transaction(db);
        db.exec(migration.sql);
        db.exec("PRAGMA user_version = " + std::to_string(migration.version));
        transaction.commit();
    }
}

} // namespace finance::storage
