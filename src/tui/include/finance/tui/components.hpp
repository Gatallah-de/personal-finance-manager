#pragma once

// The FTXUI component tree of the terminal UI. Separate from app.hpp so that only code that
// drives the UI directly (the event loop and the tests) depends on FTXUI.

#include <finance/storage/database.hpp>

#include <ftxui/component/component.hpp>

#include <functional>

namespace finance::tui {

/// Builds the whole UI on top of the database. `quit` is called when the user quits.
ftxui::Component make_app(storage::Database& db, std::function<void()> quit);

} // namespace finance::tui
