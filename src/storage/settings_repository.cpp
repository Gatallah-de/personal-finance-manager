#include <finance/storage/settings_repository.hpp>

namespace finance::storage {

std::optional<std::string> SettingsRepository::get(std::string_view key) {
    auto statement = db_.prepare("SELECT value FROM settings WHERE key = ?");
    statement.bind(1, key);
    if (!statement.step()) {
        return std::nullopt;
    }
    return statement.column_text(0);
}

void SettingsRepository::set(std::string_view key, std::string_view value) {
    db_.prepare("INSERT INTO settings (key, value) VALUES (?, ?) "
                "ON CONFLICT (key) DO UPDATE SET value = excluded.value")
        .bind(1, key)
        .bind(2, value)
        .run();
}

void SettingsRepository::remove(std::string_view key) {
    db_.prepare("DELETE FROM settings WHERE key = ?").bind(1, key).run();
}

std::map<std::string, std::string> SettingsRepository::all() {
    auto statement = db_.prepare("SELECT key, value FROM settings ORDER BY key");
    std::map<std::string, std::string> result;
    while (statement.step()) {
        result.emplace(statement.column_text(0), statement.column_text(1));
    }
    return result;
}

} // namespace finance::storage
