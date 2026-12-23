#pragma once

#include <finance/storage/database.hpp>

namespace finance::tui {

/// Runs the interactive terminal UI full-screen until the user quits. Returns the exit code.
int run(storage::Database& db);

} // namespace finance::tui
