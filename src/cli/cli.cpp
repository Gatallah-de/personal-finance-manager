#include "context.hpp"
#include <finance/app/errors.hpp>
#include <finance/app/open.hpp>
#include <finance/app/paths.hpp>
#include <finance/cli/cli.hpp>
#include <finance/core/version.hpp>
#include <finance/storage/sqlite_info.hpp>
#include <finance/tui/app.hpp>

#include <CLI/CLI.hpp>

#include <iostream>
#include <string>

namespace finance::cli {

// --- Context ----------------------------------------------------------------------------

std::filesystem::path Context::database_path() const {
    std::optional<std::filesystem::path> explicit_path;
    if (!db_option.empty()) {
        explicit_path = app::utf8_to_path(db_option);
    }
    return app::resolve_database_path(explicit_path);
}

storage::Database& Context::database() {
    if (!db_) {
        db_.emplace(app::open_database(database_path()));
    }
    return *db_;
}

app::Ledger& Context::ledger() {
    if (!ledger_) {
        ledger_.emplace(database());
    }
    return *ledger_;
}

app::ImportService& Context::importer() {
    if (!importer_) {
        importer_.emplace(database());
    }
    return *importer_;
}

app::Config& Context::config() {
    if (!config_) {
        config_.emplace(database());
    }
    return *config_;
}

app::RuleService& Context::rules() {
    if (!rules_) {
        rules_.emplace(database());
    }
    return *rules_;
}

// --- Shared helpers ---------------------------------------------------------------------

core::Money parse_amount_argument(const std::string& text) {
    if (auto amount = core::parse_money_lenient(text)) {
        return *amount;
    }
    throw app::UserError("invalid amount '" + text +
                         "': use digits with at most two decimals, e.g. 12.50, 12,50 or 1.234,56");
}

core::Date parse_date_argument(const std::string& text) {
    if (auto date = core::parse_iso_date(text)) {
        return *date;
    }
    throw app::UserError("invalid date '" + text + "': expected YYYY-MM-DD");
}

std::string format_amount(core::Money amount) {
    return core::format_money(amount);
}

// --- Entry points -----------------------------------------------------------------------

int run(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    CLI::App app{"Personal finance manager: import bank CSVs, categorise, budget, report.",
                 "finance"};
    app.set_version_flag("-V,--version", "finance " + std::string(core::version()) + " (SQLite " +
                                             std::string(storage::sqlite_version()) + ")");
    app.require_subcommand(0, 1);
    app.fallthrough(); // allow global options such as --db after the subcommand

    Context context(out, err);
    app.add_option("--db", context.db_option,
                   "Database file (default: $FINANCE_DB, else the user data directory)");

    register_info_command(app, context);
    register_account_commands(app, context);
    register_category_commands(app, context);
    register_transaction_commands(app, context);
    register_import_commands(app, context);
    register_rule_commands(app, context);
    register_config_commands(app, context);

    std::vector<const char*> argv{"finance"};
    for (const auto& arg : args) {
        argv.push_back(arg.c_str());
    }

    try {
        app.parse(static_cast<int>(argv.size()), argv.data());
    } catch (const CLI::ParseError& e) {
        return app.exit(e, out, err);
    } catch (const app::UserError& e) {
        err << "error: " << e.what() << '\n';
        return 1;
    } catch (const storage::DatabaseError& e) {
        err << "database error: " << e.what() << '\n';
        return 2;
    } catch (const std::exception& e) {
        err << "error: " << e.what() << '\n';
        return 2;
    }

    if (app.get_subcommands().empty()) {
        out << tui::render_placeholder() << '\n';
    }
    return 0;
}

int run_main(int argc, char** argv) {
    CLI::App converter; // ensure_utf8 keeps the converted strings alive in the App
    char** utf8_argv = converter.ensure_utf8(argv);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(utf8_argv[i]);
    }
    return run(args, std::cout, std::cerr);
}

} // namespace finance::cli
