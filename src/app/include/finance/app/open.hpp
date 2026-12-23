#pragma once

#include <finance/storage/database.hpp>

#include <filesystem>

namespace finance::app {

/// Opens (creating the file and its directory if needed) and migrates a database.
storage::Database open_database(const std::filesystem::path& path);

} // namespace finance::app
