#include <finance/storage/sqlite_info.hpp>

#include <sqlite3.h>

namespace finance::storage {

std::string_view sqlite_version() noexcept {
    return sqlite3_libversion();
}

bool sqlite_has_fts5() noexcept {
    return sqlite3_compileoption_used("ENABLE_FTS5") == 1;
}

} // namespace finance::storage
