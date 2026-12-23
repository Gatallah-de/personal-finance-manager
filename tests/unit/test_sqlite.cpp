#include <finance/storage/sqlite_info.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string_view>

TEST_CASE("linked SQLite is a 3.x release", "[storage]") {
    CHECK(finance::storage::sqlite_version().starts_with("3."));
}

TEST_CASE("linked SQLite has FTS5 for transaction search", "[storage]") {
    CHECK(finance::storage::sqlite_has_fts5());
}
