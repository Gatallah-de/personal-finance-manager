#pragma once

#include <finance/app/config.hpp>
#include <finance/app/importer.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/reports.hpp>
#include <finance/app/rules.hpp>
#include <finance/core/date.hpp>
#include <finance/core/money.hpp>
#include <finance/storage/database.hpp>

#include <CLI/CLI.hpp>

#include <filesystem>
#include <optional>
#include <ostream>
#include <set>
#include <string>

namespace finance::cli {

/// State shared by all commands of one invocation. The database is opened lazily, so
/// commands such as --help or --version never touch it.
class Context {
public:
    Context(std::ostream& output, std::ostream& errors) : out(output), err(errors) {}

    std::ostream& out;
    std::ostream& err;
    std::string db_option; // --db, UTF-8

    [[nodiscard]] std::filesystem::path database_path() const;
    storage::Database& database();
    app::Ledger& ledger();
    app::ImportService& importer();
    app::Config& config();
    app::RuleService& rules();

private:
    std::optional<storage::Database> db_;
    std::optional<app::Ledger> ledger_;
    std::optional<app::ImportService> importer_;
    std::optional<app::Config> config_;
    std::optional<app::RuleService> rules_;
};

// Command groups (one file each).
void register_info_command(CLI::App& app, Context& context);
void register_account_commands(CLI::App& app, Context& context);
void register_category_commands(CLI::App& app, Context& context);
void register_transaction_commands(CLI::App& app, Context& context);
void register_import_commands(CLI::App& app, Context& context);
void register_config_commands(CLI::App& app, Context& context);
void register_rule_commands(CLI::App& app, Context& context);
void register_report_and_budget_commands(CLI::App& app, Context& context);
void register_recurring_commands(CLI::App& app, Context& context);
/// Links new bookings to recurring payments and hints at newly detected ones.
void print_recurring_after_import(Context& context);

/// Prints budget warnings (80 % or more used) for the months, optionally for one category.
void print_budget_warnings(Context& context, const std::set<app::Month>& months,
                           std::optional<core::Id> only_category = std::nullopt);

// Parsing helpers shared by commands; they throw app::UserError with a helpful message.
core::Money parse_amount_argument(const std::string& text);
core::Date parse_date_argument(const std::string& text);

/// Display helper: amounts in the configured number format ("-1.234,56" by default).
std::string format_amount(core::Money amount);
/// Amounts for CSV output: always "-1234.56", whatever the display format.
std::string csv_amount(core::Money amount);

} // namespace finance::cli
