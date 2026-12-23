#include "context.hpp"
#include "table.hpp"
#include <finance/app/errors.hpp>
#include <finance/core/csv_writer.hpp>
#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>

#include <map>
#include <memory>
#include <optional>

namespace finance::cli {

namespace {

/// Account and category names by id, loaded once per command for display.
struct Names {
    std::map<core::Id, core::Account> accounts;
    std::map<core::Id, std::string> categories;

    explicit Names(app::Ledger& ledger) {
        for (auto& a : ledger.accounts()) {
            accounts.emplace(a.id, a);
        }
        for (auto& c : ledger.categories()) {
            categories.emplace(c.id, c.name);
        }
    }
    [[nodiscard]] std::string account(core::Id id) const {
        const auto it = accounts.find(id);
        return it == accounts.end() ? "?" : it->second.name;
    }
    [[nodiscard]] std::string currency(core::Id id) const {
        const auto it = accounts.find(id);
        return it == accounts.end() ? "" : it->second.currency;
    }
    [[nodiscard]] std::string category(const std::optional<core::Id>& id) const {
        if (!id) {
            return "";
        }
        const auto it = categories.find(*id);
        return it == categories.end() ? "?" : it->second;
    }
};

std::string one_line(const core::Transaction& t, const Names& names) {
    std::string line = "#" + std::to_string(t.id) + "  " + core::format_iso_date(t.booking_date) +
                       "  " + format_amount(t.amount) + " " + names.currency(t.account_id) + "  " +
                       core::display_payee(t.payee);
    if (const auto category = names.category(t.category_id); !category.empty()) {
        line += "  [" + category + "]";
    }
    return line;
}

// --- tx add ---------------------------------------------------------------------------

void register_add(CLI::App& tx, Context& context) {
    struct Options {
        std::string account, date, amount, expense, income, payee, purpose, notes, category;
    };
    auto o = std::make_shared<Options>();
    auto* add = tx.add_subcommand("add", "Add a transaction by hand");
    add->add_option("--account,-a", o->account, "Account name (optional if there is only one)");
    add->add_option("--date,-d", o->date, "Booking date YYYY-MM-DD (default: today)");
    auto* amount = add->add_option("--amount", o->amount,
                                   "Signed amount: negative for money out, e.g. --amount=-12.50");
    auto* expense = add->add_option("--expense,-e", o->expense, "Money out, e.g. -e 12.50");
    auto* income = add->add_option("--income,-i", o->income, "Money in, e.g. -i 2500");
    amount->excludes(expense, income);
    expense->excludes(income);
    add->add_option("--payee,-p", o->payee, "Who was paid or who paid you")->required();
    add->add_option("--purpose", o->purpose, "Description / reference");
    add->add_option("--category,-c", o->category, "Category name");
    add->add_option("--notes", o->notes, "Private notes");

    add->callback([&context, o, amount, expense, income] {
        app::NewTransaction input;
        if (amount->count() > 0) {
            input.amount = parse_amount_argument(o->amount);
        } else if (expense->count() > 0) {
            input.amount = -parse_amount_argument(o->expense);
        } else if (income->count() > 0) {
            input.amount = parse_amount_argument(o->income);
        } else {
            throw app::UserError("give the amount with --expense, --income or --amount");
        }
        if ((expense->count() > 0 || income->count() > 0) &&
            input.amount.is_negative() != (expense->count() > 0)) {
            throw app::UserError("--expense and --income take a positive amount");
        }
        input.account = o->account;
        input.date = o->date.empty() ? core::today() : parse_date_argument(o->date);
        input.payee = o->payee;
        input.purpose = o->purpose;
        input.notes = o->notes;
        input.category = o->category;

        auto& ledger = context.ledger();
        const auto created = ledger.add_transaction(input);
        context.out << "Added " << one_line(created, Names(ledger)) << '\n';
        if (created.category_id) {
            print_budget_warnings(context,
                                  {created.booking_date.year() / created.booking_date.month()},
                                  created.category_id);
        }
    });
}

// --- tx edit --------------------------------------------------------------------------

void register_edit(CLI::App& tx, Context& context) {
    struct Options {
        core::Id id = 0;
        std::optional<std::string> account, date, amount, payee, purpose, notes, category;
        bool clear_category = false;
        bool auto_category = false;
    };
    auto o = std::make_shared<Options>();
    auto* edit = tx.add_subcommand("edit", "Change fields of a transaction");
    edit->add_option("id", o->id, "Transaction id")->required();
    edit->add_option("--account,-a", o->account, "Move to another account");
    edit->add_option("--date,-d", o->date, "Booking date YYYY-MM-DD");
    edit->add_option("--amount", o->amount, "Signed amount, e.g. --amount=-12.50");
    edit->add_option("--payee,-p", o->payee, "Payee");
    edit->add_option("--purpose", o->purpose, "Description / reference");
    edit->add_option("--notes", o->notes, "Private notes");
    auto* category = edit->add_option("--category,-c", o->category, "Set the category");
    auto* clear = edit->add_flag("--clear-category", o->clear_category, "Remove the category")
                      ->excludes(category);
    edit->add_flag("--auto", o->auto_category,
                   "Let rules and bank categories decide the category again")
        ->excludes(category)
        ->excludes(clear);

    edit->callback([&context, o] {
        app::TransactionPatch patch;
        patch.account = o->account;
        if (o->date) {
            patch.date = parse_date_argument(*o->date);
        }
        if (o->amount) {
            patch.amount = parse_amount_argument(*o->amount);
        }
        patch.payee = o->payee;
        patch.purpose = o->purpose;
        patch.notes = o->notes;
        patch.category = o->category;
        patch.clear_category = o->clear_category;
        patch.auto_category = o->auto_category;
        if (!patch.account && !patch.date && !patch.amount && !patch.payee && !patch.purpose &&
            !patch.notes && !patch.category && !patch.clear_category && !patch.auto_category) {
            throw app::UserError("nothing to change; see finance tx edit --help");
        }
        auto& ledger = context.ledger();
        const auto updated = ledger.update_transaction(o->id, patch);
        context.out << "Updated " << one_line(updated, Names(ledger)) << '\n';
    });
}

// --- tx delete / show -----------------------------------------------------------------

void register_delete(CLI::App& tx, Context& context) {
    auto id = std::make_shared<core::Id>(0);
    auto* remove = tx.add_subcommand("delete", "Delete a transaction");
    remove->alias("rm");
    remove->add_option("id", *id, "Transaction id")->required();
    remove->callback([&context, id] {
        auto& ledger = context.ledger();
        const Names names(ledger); // before deleting, so the account still resolves
        const auto removed = ledger.remove_transaction(*id);
        context.out << "Deleted " << one_line(removed, names) << '\n';
    });
}

void register_show(CLI::App& tx, Context& context) {
    auto id = std::make_shared<core::Id>(0);
    auto* show = tx.add_subcommand("show", "Show all fields of a transaction");
    show->add_option("id", *id, "Transaction id")->required();
    show->callback([&context, id] {
        auto& ledger = context.ledger();
        const auto t = ledger.transaction(*id);
        const Names names(ledger);
        auto& out = context.out;
        out << "id             " << t.id << '\n';
        out << "account        " << names.account(t.account_id) << '\n';
        out << "date           " << core::format_iso_date(t.booking_date) << '\n';
        if (t.value_date) {
            out << "value date     " << core::format_iso_date(*t.value_date) << '\n';
        }
        out << "amount         " << format_amount(t.amount) << ' ' << names.currency(t.account_id)
            << '\n';
        out << "payee          " << core::display_payee(t.payee) << '\n';
        if (core::display_payee(t.payee) != t.payee) {
            out << "payee (bank)   " << t.payee << '\n';
        }
        out << "purpose        " << t.purpose << '\n';
        if (!t.counterparty_iban.empty()) {
            out << "iban           " << t.counterparty_iban << '\n';
        }
        if (!t.booking_text.empty()) {
            out << "booking text   " << t.booking_text << '\n';
        }
        if (!t.bank_category.empty()) {
            out << "bank category  " << t.bank_category << '\n';
        }
        if (t.import_batch_id) {
            out << "import         #" << *t.import_batch_id << '\n';
        }
        out << "category       " << names.category(t.category_id);
        if (t.category_id) {
            out << " (";
            if (t.category_source == core::CategorySource::Rule) {
                out << (t.rule_id ? "rule #" + std::to_string(*t.rule_id) : "own transfer");
            } else if (t.category_source == core::CategorySource::Import) {
                out << "bank category";
            } else {
                out << core::to_string(t.category_source);
            }
            out << ')';
        }
        out << '\n';
        out << "notes          " << t.notes << '\n';
    });
}

// --- tx list / search -----------------------------------------------------------------

struct ListOptions {
    std::string account, category, from, to, min, max, search, format = "table";
    bool uncategorized = false;
    std::size_t limit = 0;
};

void add_filter_options(CLI::App& command, ListOptions& o) {
    command.add_option("--account,-a", o.account, "Only this account");
    auto* category = command.add_option("--category,-c", o.category, "Only this category");
    command.add_flag("--uncategorized,-u", o.uncategorized, "Only transactions without category")
        ->excludes(category);
    command.add_option("--from", o.from, "Booked on or after YYYY-MM-DD");
    command.add_option("--to", o.to, "Booked on or before YYYY-MM-DD");
    command.add_option("--min", o.min, "Amount at least, e.g. --min=-100");
    command.add_option("--max", o.max, "Amount at most, e.g. --max=-50");
    command.add_option("--limit,-n", o.limit, "Show at most N transactions (newest first)");
    command.add_option("--format,-f", o.format, "table or csv")
        ->capture_default_str()
        ->check(CLI::IsMember({"table", "csv"}));
}

void print_transactions(Context& context, const ListOptions& o) {
    app::TransactionQuery query;
    query.account = o.account;
    query.category = o.category;
    query.uncategorized_only = o.uncategorized;
    if (!o.from.empty()) {
        query.from = parse_date_argument(o.from);
    }
    if (!o.to.empty()) {
        query.to = parse_date_argument(o.to);
    }
    if (!o.min.empty()) {
        query.min_amount = parse_amount_argument(o.min);
    }
    if (!o.max.empty()) {
        query.max_amount = parse_amount_argument(o.max);
    }
    query.search = o.search;
    query.limit = o.limit;

    auto& ledger = context.ledger();
    const auto transactions = ledger.find_transactions(query);
    const Names names(ledger);

    if (o.format == "csv") {
        core::write_csv_row(context.out,
                            {"id", "date", "value_date", "account", "amount", "currency", "payee",
                             "purpose", "counterparty_iban", "category", "notes"});
        for (const auto& t : transactions) {
            core::write_csv_row(context.out,
                                {std::to_string(t.id), core::format_iso_date(t.booking_date),
                                 t.value_date ? core::format_iso_date(*t.value_date) : "",
                                 names.account(t.account_id), csv_amount(t.amount),
                                 names.currency(t.account_id), t.payee, t.purpose,
                                 t.counterparty_iban, names.category(t.category_id), t.notes});
        }
        return;
    }

    if (transactions.empty()) {
        context.out << "No transactions found.\n";
        return;
    }
    Table table({{"ID", Align::Right},
                 {"Date"},
                 {"Account"},
                 {"Amount", Align::Right},
                 {"Payee"},
                 {"Purpose"},
                 {"Category"}});
    std::map<std::string, core::Money> totals; // per currency: never add EUR to USD
    for (const auto& t : transactions) {
        table.add_row({std::to_string(t.id), core::format_iso_date(t.booking_date),
                       names.account(t.account_id), format_amount(t.amount),
                       core::utf8_truncate(core::display_payee(t.payee), 28),
                       core::utf8_truncate(t.purpose, 40), names.category(t.category_id)});
        totals[names.currency(t.account_id)] += t.amount;
    }
    table.print(context.out);
    context.out << '\n' << transactions.size() << " transaction(s), total";
    for (const auto& [currency, total] : totals) {
        context.out << ' ' << format_amount(total) << ' ' << currency;
    }
    context.out << '\n';
}

void register_list(CLI::App& tx, Context& context) {
    auto o = std::make_shared<ListOptions>();
    auto* list = tx.add_subcommand("list", "List transactions, newest first");
    list->alias("ls");
    add_filter_options(*list, *o);
    list->add_option("--search,-s", o->search, "Full-text search in payee, purpose and notes");
    list->callback([&context, o] { print_transactions(context, *o); });
}

void register_search(CLI::App& tx, Context& context) {
    auto o = std::make_shared<ListOptions>();
    auto* search = tx.add_subcommand(
        "search", "Full-text search in payee, purpose and notes (prefix match, any order)");
    search->add_option("text", o->search, "Words to search for, e.g. \"rewe\"")->required();
    add_filter_options(*search, *o);
    search->callback([&context, o] { print_transactions(context, *o); });
}

} // namespace

void register_transaction_commands(CLI::App& app, Context& context) {
    auto* tx = app.add_subcommand("tx", "Add, edit, delete, list and search transactions");
    tx->alias("transaction");
    tx->require_subcommand(1);
    register_add(*tx, context);
    register_edit(*tx, context);
    register_delete(*tx, context);
    register_show(*tx, context);
    register_list(*tx, context);
    register_search(*tx, context);
}

} // namespace finance::cli
