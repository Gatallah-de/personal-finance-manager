#include "context.hpp"
#include "table.hpp"
#include <finance/app/errors.hpp>
#include <finance/app/recurring.hpp>
#include <finance/core/csv_writer.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/category_repository.hpp>

#include <memory>
#include <set>
#include <sstream>

namespace finance::cli {

namespace {

/// --amount (signed), --expense or --income (positive), as for tx add.
struct AmountOptions {
    std::string amount, expense, income;
    CLI::Option* amount_option = nullptr;
    CLI::Option* expense_option = nullptr;
    CLI::Option* income_option = nullptr;

    void add_to(CLI::App& command) {
        amount_option =
            command.add_option("--amount", amount, "Signed amount, e.g. --amount=-9.99");
        expense_option = command.add_option("--expense,-e", expense, "Money out, e.g. -e 9.99");
        income_option = command.add_option("--income,-i", income, "Money in, e.g. -i 2500");
        amount_option->excludes(expense_option, income_option);
        expense_option->excludes(income_option);
    }

    [[nodiscard]] std::optional<core::Money> value() const {
        if (amount_option->count() > 0) {
            return parse_amount_argument(amount);
        }
        const bool out = expense_option->count() > 0;
        if (!out && income_option->count() == 0) {
            return std::nullopt;
        }
        const auto money = parse_amount_argument(out ? expense : income);
        if (money.is_negative()) {
            throw app::UserError("--expense and --income take a positive amount");
        }
        return out ? -money : money;
    }
};

core::Frequency frequency_argument(const std::string& text) {
    if (const auto f = core::parse_frequency(text)) {
        return *f;
    }
    throw app::UserError("frequency must be weekly, monthly, quarterly or yearly");
}

std::string flags(const core::Recurring& r) {
    std::string result;
    if (r.auto_create) {
        result += "auto";
    }
    if (!r.active) {
        result += std::string(result.empty() ? "" : ", ") + "paused";
    }
    return result;
}

std::string category_name(Context& context, const std::optional<core::Id>& id) {
    if (!id) {
        return "";
    }
    const auto category = storage::CategoryRepository(context.database()).find(*id);
    return category ? category->name : "";
}

void print_view(Context& context, const app::RecurringView& v) {
    const auto& r = v.recurring;
    auto& out = context.out;
    out << "#" << r.id << "  " << r.name << '\n'
        << "  amount     " << format_amount(r.amount) << " " << core::to_string(r.frequency);
    if (!r.tolerance.is_zero()) {
        out << " (+- " << format_amount(r.tolerance) << ")";
    }
    out << '\n'
        << "  per month  " << format_amount(v.monthly()) << '\n'
        << "  payee      contains \"" << r.payee_pattern << "\"\n"
        << "  account    " << v.account << '\n'
        << "  category   " << (v.category.empty() ? "-" : v.category) << '\n'
        << "  schedule   from " << core::format_iso_date(r.anchor) << ", next due "
        << core::format_iso_date(r.next_due) << '\n'
        << "  bookings   " << v.bookings;
    if (v.last_booking) {
        out << ", last " << core::format_iso_date(*v.last_booking);
    }
    out << '\n';
    if (!flags(r).empty()) {
        out << "  flags      " << flags(r) << '\n';
    }
}

std::vector<std::size_t> parse_indices(const std::string& text, std::size_t count) {
    std::vector<std::size_t> result;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ',')) {
        const std::string trimmed(core::trim(item));
        std::size_t n = 0;
        for (const char c : trimmed) {
            if (c < '0' || c > '9') {
                n = 0;
                break;
            }
            n = n * 10 + static_cast<std::size_t>(c - '0');
        }
        if (n == 0 || n > count) {
            throw app::UserError("'" + trimmed + "' is not a number from the list (1-" +
                                 std::to_string(count) + ")");
        }
        result.push_back(n);
    }
    return result;
}

void register_list(CLI::App& recurring, Context& context) {
    auto all = std::make_shared<bool>(false);
    auto* list = recurring.add_subcommand("list", "Recurring payments, by next due date");
    list->alias("ls");
    list->add_flag("--all", *all, "Include paused ones");
    list->callback([&context, all] {
        app::RecurringService service(context.database());
        service.sync();
        const auto views = service.list();
        if (views.empty()) {
            context.out << "No recurring payments. Find them in your bookings with: finance "
                           "recurring detect\n";
            return;
        }
        Table table({{"ID", Align::Right},
                     {"Name"},
                     {"Amount", Align::Right},
                     {"Every"},
                     {"Next due"},
                     {"Category"},
                     {"Booked", Align::Right},
                     {""}});
        core::Money income, spending;
        for (const auto& v : views) {
            const auto& r = v.recurring;
            if (!r.active && !*all) {
                continue;
            }
            table.add_row({std::to_string(r.id), core::utf8_truncate(r.name, 28),
                           format_amount(r.amount), std::string(core::to_string(r.frequency)),
                           core::format_iso_date(r.next_due), v.category,
                           std::to_string(v.bookings), flags(r)});
            if (r.active) {
                (r.amount.is_negative() ? spending : income) += v.monthly();
            }
        }
        table.print(context.out);
        context.out << "\nPer month: income " << format_amount(income) << ", payments "
                    << format_amount(spending) << ", net " << format_amount(income + spending)
                    << '\n';
    });
}

void register_add(CLI::App& recurring, Context& context) {
    struct Options : AmountOptions {
        std::string name, every = "monthly", start, payee, category, account, tolerance;
        bool auto_create = false;
    };
    auto o = std::make_shared<Options>();
    auto* add = recurring.add_subcommand(
        "add", "Add a recurring payment, e.g. recurring add Miete -e 900 --start 2027-01-01");
    add->add_option("name", o->name, "Name, also the payee pattern unless --payee is given")
        ->required();
    o->add_to(*add);
    add->add_option("--every", o->every, "weekly, monthly (default), quarterly or yearly");
    add->add_option("--start,-d", o->start, "First due date YYYY-MM-DD (default: today)");
    add->add_option("--payee,-p", o->payee, "Text the bank's payee contains");
    add->add_option("--category,-c", o->category, "Category");
    add->add_option("--account,-a", o->account, "Account (default: the only one)");
    add->add_option("--tolerance", o->tolerance, "Allowed difference in amount, e.g. 1.00");
    add->add_flag("--auto", o->auto_create,
                  "Book it automatically when due (finance recurring run, or the UI)");
    add->callback([&context, o] {
        app::RecurringSpec spec;
        spec.name = o->name;
        const auto amount = o->value();
        if (!amount) {
            throw app::UserError("give the amount with --expense, --income or --amount");
        }
        spec.amount = *amount;
        spec.frequency = frequency_argument(o->every);
        spec.start = o->start.empty() ? core::today() : parse_date_argument(o->start);
        spec.payee_pattern = o->payee;
        spec.category = o->category;
        spec.account = o->account;
        if (!o->tolerance.empty()) {
            spec.tolerance = parse_amount_argument(o->tolerance);
        }
        spec.auto_create = o->auto_create;
        const auto v = app::RecurringService(context.database()).add(spec);
        context.out << "Added recurring payment #" << v.recurring.id << " (" << v.bookings
                    << " existing booking(s) linked, next due "
                    << core::format_iso_date(v.recurring.next_due) << ")\n";
    });
}

void register_edit(CLI::App& recurring, Context& context) {
    struct Options : AmountOptions {
        core::Id id = 0;
        std::optional<std::string> name, every, start, next_due, payee, category, tolerance;
        bool auto_on = false, auto_off = false, pause = false, resume = false;
    };
    auto o = std::make_shared<Options>();
    auto* edit = recurring.add_subcommand("edit", "Change a recurring payment");
    edit->add_option("id", o->id, "Id from recurring list")->required();
    edit->add_option("--name", o->name, "New name");
    o->add_to(*edit);
    edit->add_option("--every", o->every, "weekly, monthly, quarterly or yearly");
    edit->add_option("--start", o->start, "Move the schedule: new first due date");
    edit->add_option("--next-due", o->next_due, "Set the next due date (e.g. to skip one)");
    edit->add_option("--payee,-p", o->payee, "Text the bank's payee contains");
    edit->add_option("--category,-c", o->category, "Category (\"\" removes it)");
    edit->add_option("--tolerance", o->tolerance, "Allowed difference in amount");
    auto* on = edit->add_flag("--auto", o->auto_on, "Book it automatically when due");
    edit->add_flag("--no-auto", o->auto_off, "Stop booking it automatically")->excludes(on);
    auto* pause = edit->add_flag("--pause", o->pause, "Keep it but stop expecting it");
    edit->add_flag("--resume", o->resume, "Expect it again")->excludes(pause);
    edit->callback([&context, o] {
        app::RecurringPatch patch;
        patch.name = o->name;
        patch.amount = o->value();
        if (o->every) {
            patch.frequency = frequency_argument(*o->every);
        }
        if (o->start) {
            patch.start = parse_date_argument(*o->start);
        }
        if (o->next_due) {
            patch.next_due = parse_date_argument(*o->next_due);
        }
        patch.payee_pattern = o->payee;
        patch.category = o->category;
        if (o->tolerance) {
            patch.tolerance = parse_amount_argument(*o->tolerance);
        }
        if (o->auto_on || o->auto_off) {
            patch.auto_create = o->auto_on;
        }
        if (o->pause || o->resume) {
            patch.active = o->resume;
        }
        const auto v = app::RecurringService(context.database()).update(o->id, patch);
        context.out << "Updated:\n";
        print_view(context, v);
    });
}

void register_show_and_delete(CLI::App& recurring, Context& context) {
    auto show_id = std::make_shared<core::Id>(0);
    auto* show = recurring.add_subcommand("show", "Details and the linked bookings");
    show->add_option("id", *show_id, "Id")->required();
    show->callback([&context, show_id] {
        app::RecurringService service(context.database());
        service.sync();
        print_view(context, service.get(*show_id));
        const auto bookings = service.bookings(*show_id);
        if (bookings.empty()) {
            return;
        }
        context.out << '\n';
        Table table({{"ID", Align::Right}, {"Date"}, {"Amount", Align::Right}, {"Payee"}});
        for (const auto& b : bookings) {
            table.add_row({std::to_string(b.id), core::format_iso_date(b.date),
                           format_amount(b.amount), core::utf8_truncate(b.payee, 40)});
        }
        table.print(context.out);
    });

    auto delete_id = std::make_shared<core::Id>(0);
    auto* remove = recurring.add_subcommand("delete", "Delete (the bookings stay)");
    remove->alias("rm");
    remove->add_option("id", *delete_id, "Id")->required();
    remove->callback([&context, delete_id] {
        app::RecurringService service(context.database());
        const auto name = service.get(*delete_id).recurring.name;
        service.remove(*delete_id);
        context.out << "Deleted recurring payment #" << *delete_id << " (" << name
                    << "); its bookings stay\n";
    });
}

void register_detect(CLI::App& recurring, Context& context) {
    struct Options {
        std::string accept;
        bool accept_all = false;
    };
    auto o = std::make_shared<Options>();
    auto* detect = recurring.add_subcommand(
        "detect", "Find payments in your bookings that repeat (subscriptions, rent, salary)");
    auto* accept =
        detect->add_option("--accept", o->accept, "Add the listed candidates, e.g. --accept 1,3");
    detect->add_flag("--accept-all", o->accept_all, "Add all candidates")->excludes(accept);
    detect->callback([&context, o] {
        app::RecurringService service(context.database());
        service.sync();
        const auto candidates = service.detect();
        if (candidates.empty()) {
            context.out << "No new recurring payments found.\n";
            return;
        }
        std::vector<std::size_t> chosen;
        if (o->accept_all) {
            for (std::size_t i = 1; i <= candidates.size(); ++i) {
                chosen.push_back(i);
            }
        } else if (!o->accept.empty()) {
            chosen = parse_indices(o->accept, candidates.size());
        }
        if (!chosen.empty()) {
            for (const auto n : chosen) {
                const auto v = service.accept(candidates[n - 1]);
                context.out << "Added #" << v.recurring.id << "  " << v.recurring.name << "  "
                            << format_amount(v.recurring.amount) << " "
                            << core::to_string(v.recurring.frequency) << ", next due "
                            << core::format_iso_date(v.recurring.next_due) << '\n';
            }
            return;
        }
        Table table({{"#", Align::Right},
                     {"Payee"},
                     {"Amount", Align::Right},
                     {"Every"},
                     {"Seen", Align::Right},
                     {"Since"},
                     {"Next due"},
                     {"Category"}});
        std::size_t n = 0;
        for (const auto& c : candidates) {
            std::string amount = format_amount(c.amount);
            if (!c.tolerance.is_zero()) {
                amount += " +-" + format_amount(c.tolerance);
            }
            table.add_row({std::to_string(++n), core::utf8_truncate(c.payee, 28), amount,
                           std::string(core::to_string(c.frequency)),
                           std::to_string(c.transaction_ids.size()), core::format_iso_date(c.first),
                           core::format_iso_date(c.next_due),
                           category_name(context, c.category_id)});
        }
        table.print(context.out);
        context.out << "\nAdd them with: finance recurring detect "
                    << (candidates.size() == 1 ? "--accept 1" : "--accept 1,2 (or --accept-all)")
                    << '\n';
    });
}

void register_upcoming(CLI::App& recurring, Context& context) {
    struct Options {
        int days = 30;
        std::string format = "table";
    };
    auto o = std::make_shared<Options>();
    auto* upcoming = recurring.add_subcommand("upcoming", "Payments due soon, and missed ones");
    upcoming->add_option("--days", o->days, "How far ahead (default 30)");
    upcoming->add_option("--format,-f", o->format, "table or csv")
        ->check(CLI::IsMember({"table", "csv"}));
    upcoming->callback([&context, o] {
        if (o->days < 0 || o->days > 3660) {
            throw app::UserError("--days must be between 0 and 3660");
        }
        app::RecurringService service(context.database());
        service.sync();
        const auto today = core::today();
        const auto until = core::Date{std::chrono::sys_days{today} + std::chrono::days{o->days}};
        const auto list = service.upcoming(today, until);
        if (o->format == "csv") {
            core::write_csv_row(context.out,
                                {"date", "name", "amount", "account", "category", "status"});
            for (const auto& u : list) {
                core::write_csv_row(context.out,
                                    {core::format_iso_date(u.date), u.payment.recurring.name,
                                     csv_amount(u.payment.recurring.amount), u.payment.account,
                                     u.payment.category, u.overdue ? "overdue" : "due"});
            }
            return;
        }
        if (list.empty()) {
            context.out << "Nothing due in the next " << o->days << " days.\n";
            return;
        }
        Table table({{"Date"}, {"Name"}, {"Amount", Align::Right}, {"Category"}, {""}});
        core::Money in, out;
        for (const auto& u : list) {
            const auto& r = u.payment.recurring;
            table.add_row({core::format_iso_date(u.date), core::utf8_truncate(r.name, 28),
                           format_amount(r.amount), u.payment.category,
                           u.overdue ? (r.auto_create ? "due: finance recurring run"
                                                      : "OVERDUE (no booking yet)")
                                     : (r.auto_create ? "auto" : "")});
            if (!u.overdue) {
                (r.amount.is_negative() ? out : in) += r.amount;
            }
        }
        table.print(context.out);
        context.out << "\nNext " << o->days << " days: payments " << format_amount(out)
                    << ", income " << format_amount(in) << '\n';
    });
}

void register_run(CLI::App& recurring, Context& context) {
    struct Options {
        std::string until;
        bool dry_run = false;
    };
    auto o = std::make_shared<Options>();
    auto* run = recurring.add_subcommand(
        "run", "Book the due payments marked --auto (safe to run daily, e.g. from a scheduler)");
    run->add_option("--until", o->until, "Book what is due up to this date (default: today)");
    run->add_flag("--dry-run,-n", o->dry_run, "Show what would be booked");
    run->callback([&context, o] {
        const auto until = o->until.empty() ? core::today() : parse_date_argument(o->until);
        const auto created = app::RecurringService(context.database()).run(until, o->dry_run);
        for (const auto& c : created) {
            context.out << (o->dry_run ? "Would book " : "Booked ") << core::format_iso_date(c.date)
                        << "  " << format_amount(c.amount) << "  " << c.name;
            if (c.transaction_id != 0) {
                context.out << "  (#" << c.transaction_id << ")";
            }
            context.out << '\n';
        }
        if (created.empty()) {
            context.out << "Nothing due.\n";
        } else if (o->dry_run) {
            context.out << "Dry run: nothing was saved.\n";
        }
    });
}

} // namespace

void print_recurring_after_import(Context& context) {
    app::RecurringService service(context.database());
    const auto report = service.sync();
    if (report.linked > 0) {
        context.out << "Recurring   " << report.linked << " booking(s) linked";
        if (report.replaced > 0) {
            context.out << ", " << report.replaced << " auto-created entr"
                        << (report.replaced == 1 ? "y" : "ies") << " replaced";
        }
        context.out << '\n';
    }
    const auto candidates = service.detect();
    if (!candidates.empty()) {
        context.out << candidates.size()
                    << " possible recurring payment(s) found; see: finance recurring detect\n";
    }
}

void register_recurring_commands(CLI::App& app, Context& context) {
    auto* recurring =
        app.add_subcommand("recurring", "Recurring payments: list, add, detect, upcoming, run");
    recurring->require_subcommand(1);
    register_list(*recurring, context);
    register_add(*recurring, context);
    register_edit(*recurring, context);
    register_show_and_delete(*recurring, context);
    register_detect(*recurring, context);
    register_upcoming(*recurring, context);
    register_run(*recurring, context);
}

} // namespace finance::cli
