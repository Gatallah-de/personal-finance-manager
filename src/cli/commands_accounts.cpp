#include "context.hpp"
#include "table.hpp"
#include <finance/app/errors.hpp>
#include <finance/app/paths.hpp>
#include <finance/core/version.hpp>
#include <finance/storage/migrations.hpp>
#include <finance/storage/sqlite_info.hpp>

#include <map>
#include <memory>

namespace finance::cli {

void register_info_command(CLI::App& app, Context& context) {
    auto* info = app.add_subcommand("info", "Show the database location and a summary");
    info->callback([&context] {
        auto& ledger = context.ledger();
        std::int64_t transactions = 0;
        for (const auto& stats : ledger.account_stats()) {
            transactions += stats.transaction_count;
        }
        auto& out = context.out;
        out << "finance        " << core::version() << " (SQLite " << storage::sqlite_version()
            << ")\n";
        out << "database       " << app::path_to_utf8(context.database_path()) << '\n';
        out << "schema         " << storage::schema_version(context.database()) << '\n';
        out << "accounts       " << ledger.accounts().size() << '\n';
        out << "categories     " << ledger.categories().size() << '\n';
        out << "transactions   " << transactions << '\n';
    });
}

void register_account_commands(CLI::App& app, Context& context) {
    auto* account = app.add_subcommand("account", "Manage accounts");
    account->require_subcommand(1);

    {
        struct Options {
            std::string name, iban, currency = "EUR";
        };
        auto options = std::make_shared<Options>();
        auto* add = account->add_subcommand("add", "Create an account");
        add->add_option("name", options->name, "Account name, e.g. \"Girokonto\"")->required();
        add->add_option("--iban", options->iban, "IBAN (spaces allowed; checksum is verified)");
        add->add_option("--currency", options->currency, "Three-letter currency code")
            ->capture_default_str();
        add->callback([&context, options] {
            const auto created =
                context.ledger().add_account(options->name, options->iban, options->currency);
            context.out << "Created account '" << created.name << "' (" << created.currency
                        << ")\n";
        });
    }

    {
        auto* list = account->add_subcommand("list", "List accounts with balances");
        list->alias("ls");
        list->callback([&context] {
            auto& ledger = context.ledger();
            std::map<core::Id, storage::AccountStats> stats;
            for (const auto& s : ledger.account_stats()) {
                stats[s.account_id] = s;
            }
            Table table({{"Name"},
                         {"IBAN"},
                         {"Currency"},
                         {"Transactions", Align::Right},
                         {"Balance", Align::Right}});
            for (const auto& a : ledger.accounts()) {
                const auto& s = stats[a.id];
                table.add_row({a.name, a.iban, a.currency, std::to_string(s.transaction_count),
                               format_amount(s.balance)});
            }
            if (table.empty()) {
                context.out << "No accounts yet. Create one with: finance account add NAME\n";
                return;
            }
            table.print(context.out);
        });
    }

    {
        auto name = std::make_shared<std::string>();
        auto* remove = account->add_subcommand("remove", "Delete an account without transactions");
        remove->alias("rm");
        remove->add_option("name", *name, "Account name")->required();
        remove->callback([&context, name] {
            context.ledger().remove_account(*name);
            context.out << "Deleted account '" << *name << "'\n";
        });
    }
}

void register_category_commands(CLI::App& app, Context& context) {
    auto* category = app.add_subcommand("category", "Manage categories");
    category->require_subcommand(1);

    {
        struct Options {
            std::string name, kind = "expense";
        };
        auto options = std::make_shared<Options>();
        auto* add = category->add_subcommand("add", "Create a category");
        add->add_option("name", options->name, "Category name, e.g. \"Groceries\"")->required();
        add->add_option("--kind", options->kind, "expense, income or transfer")
            ->capture_default_str()
            ->check(CLI::IsMember({"expense", "income", "transfer"}, CLI::ignore_case));
        add->callback([&context, options] {
            const auto kind = core::parse_category_kind(options->kind);
            const auto created =
                context.ledger().add_category(options->name, kind.value_or(core::CategoryKind{}));
            context.out << "Created category '" << created.name << "' ("
                        << core::to_string(created.kind) << ")\n";
        });
    }

    {
        auto* list = category->add_subcommand("list", "List categories");
        list->alias("ls");
        list->callback([&context] {
            auto& ledger = context.ledger();
            const auto counts = ledger.category_transaction_counts();
            Table table({{"Name"}, {"Kind"}, {"Transactions", Align::Right}});
            for (const auto& c : ledger.categories()) {
                const auto it = counts.find(c.id);
                table.add_row({c.name, std::string(core::to_string(c.kind)),
                               std::to_string(it == counts.end() ? 0 : it->second)});
            }
            table.print(context.out);
        });
    }

    {
        struct Options {
            std::string profile, bank_category, category;
            bool ignore = false;
        };
        auto o = std::make_shared<Options>();
        auto* map = category->add_subcommand(
            "map", "Map a bank's own category onto one of yours (also updates imported rows)");
        map->add_option("profile", o->profile, "Import profile, e.g. sparkasse")->required();
        map->add_option("bank_category", o->bank_category,
                        "The bank's category text, e.g. \"Lebensmittel und Drogerie\"")
            ->required();
        auto* target = map->add_option("category", o->category, "Your category, e.g. Groceries");
        map->add_flag("--ignore", o->ignore, "Leave rows with this bank category uncategorised")
            ->excludes(target);
        map->callback([&context, o] {
            if (!o->ignore && o->category.empty()) {
                throw app::UserError("give the target category, or --ignore");
            }
            auto& importer = context.importer();
            const auto changed =
                o->ignore ? importer.ignore_bank_category(o->profile, o->bank_category)
                          : importer.map_bank_category(o->profile, o->bank_category, o->category);
            context.out << "Mapped '" << o->bank_category << "' to "
                        << (o->ignore ? std::string("(ignored)") : "'" + o->category + "'");
            if (changed > 0) {
                context.out << "; updated " << changed << " imported transaction(s)";
            }
            context.out << '\n';
        });
    }

    {
        auto* mappings =
            category->add_subcommand("mappings", "Show how bank categories map onto yours");
        mappings->callback([&context] {
            std::map<core::Id, std::string> names;
            for (const auto& c : context.ledger().categories()) {
                names[c.id] = c.name;
            }
            Table table({{"Profile"}, {"Bank category"}, {"Category"}});
            for (const auto& m : context.importer().bank_category_mappings()) {
                table.add_row({m.profile, m.name,
                               m.ignored       ? "(ignored)"
                               : m.category_id ? names[*m.category_id]
                                               : "(unmapped)"});
            }
            table.print(context.out);
        });
    }

    {
        auto name = std::make_shared<std::string>();
        auto* remove =
            category->add_subcommand("remove", "Delete a category (its transactions are kept)");
        remove->alias("rm");
        remove->add_option("name", *name, "Category name")->required();
        remove->callback([&context, name] {
            const auto affected = context.ledger().remove_category(*name);
            context.out << "Deleted category '" << *name << "'";
            if (affected > 0) {
                context.out << "; " << affected << " transaction(s) are now uncategorised";
            }
            context.out << '\n';
        });
    }
}

} // namespace finance::cli
