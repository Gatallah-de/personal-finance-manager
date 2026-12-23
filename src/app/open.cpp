#include <finance/app/open.hpp>
#include <finance/storage/migrations.hpp>

namespace finance::app {

storage::Database open_database(const std::filesystem::path& path) {
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }
    auto db = storage::Database::open(path);
    storage::migrate(db);
    return db;
}

} // namespace finance::app
