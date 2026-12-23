#pragma once

#include <string_view>

namespace finance::storage {

/// Version of the SQLite library linked into this binary, e.g. "3.55.0".
std::string_view sqlite_version() noexcept;

/// Whether the linked SQLite was built with FTS5 full-text search (required for search).
bool sqlite_has_fts5() noexcept;

} // namespace finance::storage
