#include "context.hpp"
#include "table.hpp"
#include <finance/app/errors.hpp>
#include <finance/app/paths.hpp>
#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>

#include <map>
#include <memory>

namespace finance::cli {

namespace {

std::string outcome_text(const app::ImportRowResult& r) {
    switch (r.outcome) {
    case app::RowOutcome::Imported:
        return r.transfer ? "new (transfer)" : "new";
    case app::RowOutcome::Duplicate:
        return "duplicate";
    case app::RowOutcome::Pending:
        return "pending";
    case app::RowOutcome::ZeroAmount:
        return "zero amount";
    }
    return "";
}

void print_report(Context& context, const app::ImportReport& r, bool verbose) {
    auto& out = context.out;
    out << "Profile     " << r.profile.name << " (" << r.profile.label << ")\n";
    out << "Account     " << r.account.name << '\n';
    out << "File        " << r.file_name << ": " << r.rows << " row(s)\n";
    out << "Imported    " << r.imported << " new\n";
    if (r.duplicates + r.pending + r.zero > 0) {
        out << "Skipped     " << r.duplicates << " already imported, " << r.pending << " pending, "
            << r.zero << " with amount 0\n";
    }
    if (r.imported > 0) {
        out << "Categories  " << r.by_rule << " by rules, " << r.by_bank_category
            << " from bank categories, " << r.transfers << " transfer(s), " << r.uncategorized
            << " uncategorised\n";
    }

    if (verbose && !r.results.empty()) {
        std::map<core::Id, std::string> category_names;
        for (const auto& c : context.ledger().categories()) {
            category_names[c.id] = c.name;
        }
        Table table({{"Line", Align::Right},
                     {"Date"},
                     {"Amount", Align::Right},
                     {"Payee"},
                     {"Category"},
                     {"Result"}});
        for (const auto& row : r.results) {
            const std::string category =
                row.category_id ? category_names[*row.category_id] : row.row.bank_category;
            table.add_row(
                {std::to_string(row.row.line), core::format_iso_date(row.row.booking_date),
                 format_amount(row.row.amount),
                 core::utf8_truncate(core::display_payee(row.payee), 30),
                 core::utf8_truncate(row.category_id ? category : "", 24), outcome_text(row)});
        }
        out << '\n';
        table.print(out);
    }

    if (!r.unmapped_bank_categories.empty()) {
        out << "\nBank categories without a mapping (rows left uncategorised):\n";
        for (const auto& [name, count] : r.unmapped_bank_categories) {
            out << "  " << name << " (" << count << ")\n";
        }
        out << "Map them with: finance category map " << r.profile.name
            << " \"BANK CATEGORY\" CATEGORY\n";
    }
    if (!r.profile.verified) {
        out << "\nNote: profile '" << r.profile.name
            << "' has not been checked against a real export yet; please review the result.\n";
    }
    if (r.previous_import) {
        out << "\nNote: this file was already imported on " << r.previous_import->imported_at
            << " (import #" << r.previous_import->id << ").\n";
    }
    if (r.dry_run) {
        out << "\nDry run: nothing was saved.\n";
    } else if (r.batch_id) {
        out << "\nSaved as import #" << *r.batch_id << " (undo with: finance import undo "
            << *r.batch_id << ")\n";
    } else {
        out << "\nNothing new to import.\n";
    }
}

void print_profile(std::ostream& out, const core::ImportProfile& p) {
    const auto line = [&](std::string_view key, std::string_view value) {
        if (!value.empty()) {
            out << key << std::string(20 - key.size(), ' ') << value << '\n';
        }
    };
    line("name", p.name);
    line("label", p.label);
    line("type", p.builtin ? (p.verified ? "built-in" : "built-in, unverified") : "user-defined");
    line("delimiter", std::string(1, p.delimiter));
    line("quote", p.quote == '\0' ? "(none)" : std::string(1, p.quote));
    line("encoding", core::to_string(p.encoding));
    line("date format", p.date_format);
    line("decimal separator", std::string(1, p.numbers.decimal));
    line("thousands separator",
         p.numbers.thousands == '\0' ? "(none)" : std::string(1, p.numbers.thousands));
    line("booking date", p.booking_date);
    line("value date", p.value_date);
    line("amount", p.amount);
    line("debit", p.debit);
    line("credit", p.credit);
    line("payee", p.payee);
    line("payee (incoming)", p.payee_incoming);
    line("purpose", p.purpose);
    line("counterparty IBAN", p.counterparty_iban);
    line("own IBAN", p.own_iban);
    line("bank category", p.bank_category);
    line("booking text", p.booking_text);
    line("status", p.status);
    line("pending marker", p.pending_marker);
}

char single_char(const std::string& value, std::string_view what, bool allow_empty) {
    if (value.empty() && allow_empty) {
        return '\0';
    }
    if (value == "\\t" || value == "tab") {
        return '\t';
    }
    if (value.size() != 1) {
        throw app::UserError(std::string(what) + " must be a single character");
    }
    return value.front();
}

void register_profile_commands(CLI::App& import, Context& context) {
    auto* profiles = import.add_subcommand("profiles", "List import profiles");
    profiles->callback([&context] {
        Table table({{"Name"}, {"Type"}, {"Description"}});
        for (const auto& p : context.importer().profiles()) {
            table.add_row(
                {p.name,
                 p.builtin ? (p.verified ? "built-in" : "built-in, unverified") : "user-defined",
                 p.label});
        }
        table.print(context.out);
    });

    auto* profile = import.add_subcommand("profile", "Show, add or remove an import profile");
    profile->require_subcommand(1);

    {
        auto name = std::make_shared<std::string>();
        auto* show = profile->add_subcommand("show", "Show the settings of a profile");
        show->add_option("name", *name, "Profile name")->required();
        show->callback(
            [&context, name] { print_profile(context.out, context.importer().profile(*name)); });
    }

    {
        struct Options {
            std::string name, based_on, label, delimiter, quote, encoding, date_format, decimal,
                thousands;
            std::map<std::string, std::string> columns;
        };
        auto o = std::make_shared<Options>();
        auto* add = profile->add_subcommand(
            "add", "Define a profile for another bank's CSV export (columns by header name)");
        add->add_option("name", o->name, "Name of the new profile")->required();
        add->add_option("--based-on", o->based_on, "Start from this profile's settings");
        add->add_option("--label", o->label, "Description");
        add->add_option("--delimiter", o->delimiter, "Field separator, e.g. ';' ',' or tab");
        auto* quote = add->add_option("--quote", o->quote, "Quote character (empty for none)");
        add->add_option("--encoding", o->encoding, "auto, utf-8 or windows-1252")
            ->check(CLI::IsMember({"auto", "utf-8", "windows-1252"}));
        add->add_option("--date-format", o->date_format, "e.g. %d.%m.%Y, %d.%m.%y, %Y-%m-%d");
        add->add_option("--decimal", o->decimal, "Decimal separator, e.g. , or .");
        auto* thousands =
            add->add_option("--thousands", o->thousands, "Thousands separator (empty for none)");
        const std::vector<std::pair<std::string, std::string>> column_options = {
            {"date", "Booking date column (required)"},
            {"value-date", "Value date column"},
            {"amount", "Signed amount column"},
            {"debit", "Money out column (instead of --col-amount)"},
            {"credit", "Money in column (instead of --col-amount)"},
            {"payee", "Payee column"},
            {"payee-incoming", "Payee column for incoming money, if different"},
            {"purpose", "Purpose / description column"},
            {"iban", "Counterparty IBAN column"},
            {"own-iban", "Column with the exported account's own IBAN"},
            {"bank-category", "The bank's own category column"},
            {"booking-text", "Booking text column (e.g. KARTENZAHLUNG)"},
            {"status", "Booked/pending status column"},
            {"pending-marker", "Text in the status column that marks pending rows"},
        };
        for (const auto& [key, help] : column_options) {
            const std::string flag = key == "pending-marker" ? "--pending-marker" : "--col-" + key;
            add->add_option(flag, o->columns[key], help);
        }
        add->callback([&context, o, quote, thousands] {
            auto& importer = context.importer();
            core::ImportProfile p;
            if (!o->based_on.empty()) {
                p = importer.profile(o->based_on);
            }
            p.name = std::string(core::trim(o->name));
            p.label = o->label.empty() ? (o->based_on.empty() ? "" : "Based on " + o->based_on)
                                       : o->label;
            if (!o->delimiter.empty()) {
                p.delimiter = single_char(o->delimiter, "--delimiter", false);
            }
            if (quote->count() > 0) { // an empty value means "no quoting"
                p.quote = single_char(o->quote, "--quote", true);
            }
            if (!o->encoding.empty()) {
                p.encoding = core::parse_encoding(o->encoding).value_or(core::Encoding::Auto);
            }
            if (!o->date_format.empty()) {
                p.date_format = o->date_format;
            }
            if (!o->decimal.empty()) {
                p.numbers.decimal = single_char(o->decimal, "--decimal", false);
            }
            if (thousands->count() > 0) { // an empty value means "no grouping"
                p.numbers.thousands = single_char(o->thousands, "--thousands", true);
            }
            const auto set = [&](const char* key, std::string& field) {
                if (const auto& value = o->columns[key]; !value.empty()) {
                    field = value;
                }
            };
            set("date", p.booking_date);
            set("value-date", p.value_date);
            set("amount", p.amount);
            set("debit", p.debit);
            set("credit", p.credit);
            set("payee", p.payee);
            set("payee-incoming", p.payee_incoming);
            set("purpose", p.purpose);
            set("iban", p.counterparty_iban);
            set("own-iban", p.own_iban);
            set("bank-category", p.bank_category);
            set("booking-text", p.booking_text);
            set("status", p.status);
            set("pending-marker", p.pending_marker);
            importer.add_profile(p);
            context.out << "Created import profile '" << p.name << "'\n";
        });
    }

    {
        auto name = std::make_shared<std::string>();
        auto* remove = profile->add_subcommand("remove", "Delete a user-defined profile");
        remove->alias("rm");
        remove->add_option("name", *name, "Profile name")->required();
        remove->callback([&context, name] {
            context.importer().remove_profile(*name);
            context.out << "Deleted import profile '" << *name << "'\n";
        });
    }
}

} // namespace

void register_import_commands(CLI::App& app, Context& context) {
    struct Options {
        std::string file, profile, account;
        bool dry_run = false;
        bool verbose = false;
    };
    auto o = std::make_shared<Options>();
    auto* import = app.add_subcommand(
        "import", "Import a bank CSV export (duplicates are skipped), or manage imports");
    import->add_option("file", o->file, "CSV file exported from online banking");
    import->add_option("--profile,-P", o->profile,
                       "Import profile, e.g. sparkasse (default: detect from the header)");
    import->add_option("--account,-a", o->account,
                       "Target account (default: the account with the file's IBAN, or the "
                       "only account)");
    import->add_flag("--dry-run,-n", o->dry_run, "Show what would be imported without saving");
    import->add_flag("--verbose,-v", o->verbose, "List every row with its result");
    import->require_subcommand(0, 1);

    auto* list = import->add_subcommand("list", "List past imports");
    list->alias("ls");
    list->callback([&context] {
        std::map<core::Id, std::string> account_names;
        for (const auto& a : context.ledger().accounts()) {
            account_names[a.id] = a.name;
        }
        const auto batches = context.importer().batches();
        if (batches.empty()) {
            context.out << "No imports yet.\n";
            return;
        }
        Table table({{"ID", Align::Right},
                     {"Imported at (UTC)"},
                     {"Account"},
                     {"Profile"},
                     {"File"},
                     {"New", Align::Right},
                     {"Duplicates", Align::Right}});
        for (const auto& b : batches) {
            table.add_row({std::to_string(b.id), b.imported_at, account_names[b.account_id],
                           b.profile, core::utf8_truncate(b.file_name, 32),
                           std::to_string(b.rows_imported), std::to_string(b.rows_duplicate)});
        }
        table.print(context.out);
    });

    auto undo_id = std::make_shared<core::Id>(0);
    auto* undo = import->add_subcommand("undo", "Delete an import and its transactions");
    undo->add_option("id", *undo_id, "Import id (default: the most recent import)");
    undo->callback([&context, undo_id] {
        std::optional<core::Id> id;
        if (*undo_id != 0) {
            id = *undo_id;
        }
        const auto result = context.importer().undo(id);
        context.out << "Undid import #" << result.batch.id << " (" << result.batch.file_name
                    << "): " << result.removed << " transaction(s) deleted\n";
        if (result.edited > 0) {
            context.out << "Note: " << result.edited
                        << " of them had been edited (category, notes or fields).\n";
        }
    });

    register_profile_commands(*import, context);

    import->callback([&context, o, import] {
        if (!import->get_subcommands().empty()) {
            return; // a subcommand ran
        }
        if (o->file.empty()) {
            throw app::UserError("give the CSV file to import; see finance import --help");
        }
        app::ImportOptions options;
        options.profile = o->profile;
        options.account = o->account;
        options.dry_run = o->dry_run;
        const auto report = context.importer().import_file(app::utf8_to_path(o->file), options);
        print_report(context, report, o->verbose);
        if (report.batch_id) {
            std::set<app::Month> months;
            for (const auto& row : report.results) {
                if (row.outcome == app::RowOutcome::Imported) {
                    months.insert(row.row.booking_date.year() / row.row.booking_date.month());
                }
            }
            print_budget_warnings(context, months);
            print_recurring_after_import(context);
        }
    });
}

void register_config_commands(CLI::App& app, Context& context) {
    auto* config = app.add_subcommand("config", "Show or change settings");
    config->require_subcommand(1);

    auto* list = config->add_subcommand("list", "Show all settings");
    list->alias("ls");
    list->callback([&context] {
        const auto values = context.config().all();
        for (const auto& setting : app::known_settings()) {
            const auto it = values.find(std::string(setting.key));
            context.out << setting.key << " = " << (it == values.end() ? "(not set)" : it->second)
                        << "\n    " << setting.description << '\n';
        }
    });

    {
        auto key = std::make_shared<std::string>();
        auto* get = config->add_subcommand("get", "Print one setting");
        get->add_option("key", *key, "Setting name")->required();
        get->callback(
            [&context, key] { context.out << context.config().get(*key).value_or("") << '\n'; });
    }
    {
        auto key = std::make_shared<std::string>();
        auto value = std::make_shared<std::string>();
        auto* set = config->add_subcommand("set", "Change a setting");
        set->add_option("key", *key, "Setting name, e.g. own-names")->required();
        set->add_option("value", *value, "New value")->required();
        set->callback([&context, key, value] {
            context.config().set(*key, *value);
            context.out << "Set " << *key << '\n';
        });
    }
    {
        auto key = std::make_shared<std::string>();
        auto* unset = config->add_subcommand("unset", "Remove a setting");
        unset->add_option("key", *key, "Setting name")->required();
        unset->callback([&context, key] {
            context.config().unset(*key);
            context.out << "Unset " << *key << '\n';
        });
    }
}

} // namespace finance::cli
