#include "context.hpp"
#include "table.hpp"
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
