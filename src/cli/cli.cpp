#include <finance/cli/cli.hpp>
#include <finance/core/version.hpp>
#include <finance/storage/sqlite_info.hpp>
#include <finance/tui/app.hpp>

#include <CLI/CLI.hpp>

#include <iostream>
#include <string>

namespace finance::cli {

namespace {

std::string version_banner() {
    return "finance " + std::string(core::version()) + " (SQLite " +
           std::string(storage::sqlite_version()) + ")";
}

} // namespace

int run(int argc, char** argv) {
    CLI::App app{"Personal finance manager: import bank CSVs, categorise, budget, report.",
                 "finance"};
    app.set_version_flag("-V,--version", version_banner());

    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    }

    std::cout << tui::render_placeholder() << '\n';
    return 0;
}

} // namespace finance::cli
