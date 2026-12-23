#include <finance/core/version.hpp>
#include <finance/tui/app.hpp>

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>

#include <string>

namespace finance::tui {

std::string render_placeholder() {
    using namespace ftxui;
    auto document = vbox({
                        text("finance " + std::string(core::version())) | bold,
                        separator(),
                        text("The interactive terminal UI arrives in milestone M4."),
                        text("Run `finance --help` for the command-line interface."),
                    }) |
                    border;
    auto screen = Screen::Create(Dimension::Fit(document));
    Render(screen, document);
    return screen.ToString();
}

} // namespace finance::tui
