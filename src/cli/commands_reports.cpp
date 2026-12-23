#include "context.hpp"
#include "table.hpp"
#include <finance/app/errors.hpp>
#include <finance/app/reports.hpp>
#include <finance/core/csv_writer.hpp>
#include <finance/core/text.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

namespace finance::cli {

namespace {

constexpr std::array<const char*, 12> kMonthNames = {
    "January", "February", "March",     "April",   "May",      "June",
    "July",    "August",   "September", "October", "November", "December"};

std::string month_name(app::Month month) {
    return std::string(kMonthNames[static_cast<unsigned>(month.month()) - 1]) + " " +
           std::to_string(static_cast<int>(month.year()));
}

std::string short_month(app::Month month) {
    return std::string(kMonthNames[static_cast<unsigned>(month.month()) - 1]).substr(0, 3);
}

/// A horizontal bar of `width` characters for value/max, with eighth-block precision.
std::string bar(std::int64_t value, std::int64_t max, int width) {
    static constexpr std::array<const char*, 8> kPartial = {"", "▏", "▎", "▍", "▌", "▋", "▊", "▉"};
    if (max <= 0 || value <= 0) {
        return "";
    }
    const std::int64_t eighths = std::min<std::int64_t>(value * width * 8 / max, width * 8);
    std::string result;
    for (std::int64_t i = 0; i < eighths / 8; ++i) {
        result += "█";
    }
    result += kPartial[static_cast<std::size_t>(eighths % 8)];
    return result;
}

std::int64_t magnitude(core::Money m) {
    return m.is_negative() ? -m.cents() : m.cents();
}

app::Month month_argument(const std::string& text) {
    if (text.empty()) {
        return app::current_month();
    }
    if (const auto month = app::parse_month(text)) {
        return *month;
    }
    throw app::UserError("invalid month '" + text + "': expected YYYY-MM, e.g. 2026-06");
}

std::string level_text(app::BudgetLevel level) {
    switch (level) {
    case app::BudgetLevel::Ok:
        return "ok";
    case app::BudgetLevel::Warning:
        return "warning";
    case app::BudgetLevel::Exceeded:
        return "EXCEEDED";
    }
    return "";
}

struct ScopeOptions {
    std::string account;
    std::string currency;
    std::string format = "table";
};

void add_scope_options(CLI::App& command, ScopeOptions& o) {
    command.add_option("--account,-a", o.account, "Only this account");
    command.add_option("--currency", o.currency, "Currency (default: the only one in use)");
    command.add_option("--format,-f", o.format, "table or csv")
        ->check(CLI::IsMember({"table", "csv"}));
}

app::ReportScope scope_of(const ScopeOptions& o) {
    return {o.account, o.currency};
}

void print_budget_table(Context& context, const std::vector<app::BudgetStatus>& statuses) {
    Table table({{"Category"},
                 {"Budget", Align::Right},
                 {"Spent", Align::Right},
                 {"Left", Align::Right},
                 {"Used", Align::Right},
                 {""},
                 {"Status"}});
    for (const auto& s : statuses) {
        table.add_row(
            {s.category, format_amount(s.budget), format_amount(s.spent),
             format_amount(s.remaining()), std::to_string(s.percent) + " %",
             bar(std::min<std::int64_t>(s.spent.cents(), s.budget.cents()), s.budget.cents(), 20),
             level_text(s.level)});
    }
    table.print(context.out);
}

// --- budget ---------------------------------------------------------------------------------

void register_budget_commands(CLI::App& app, Context& context) {
    auto* budget = app.add_subcommand("budget", "Monthly budgets per category");
    budget->alias("budgets");
    budget->require_subcommand(1);

    {
        struct Options {
            std::string category, amount, from;
        };
        auto o = std::make_shared<Options>();
        auto* set = budget->add_subcommand(
            "set", "Set the monthly budget of a category, e.g. budget set Groceries 400");
        set->add_option("category", o->category, "Expense category")->required();
        set->add_option("amount", o->amount, "Amount per month")->required();
        set->add_option("--from", o->from, "First month YYYY-MM (default: this month)");
        set->callback([&context, o] {
            const auto amount = parse_amount_argument(o->amount);
            const auto from = month_argument(o->from);
            app::BudgetService(context.database()).set(o->category, amount, from);
            context.out << "Budget for " << o->category << ": " << format_amount(amount)
                        << " per month from " << app::format_month(from) << '\n';
        });
    }
    {
        auto category = std::make_shared<std::string>();
        auto* remove = budget->add_subcommand("remove", "Remove the budget of a category");
        remove->alias("rm");
        remove->add_option("category", *category, "Category")->required();
        remove->callback([&context, category] {
            if (app::BudgetService(context.database()).remove(*category)) {
                context.out << "Removed the budget of " << *category << '\n';
            } else {
                context.out << *category << " has no budget\n";
            }
        });
    }
    {
        struct Options : ScopeOptions {
            std::string month;
            bool all = false;
        };
        auto o = std::make_shared<Options>();
        auto* list = budget->add_subcommand("list", "Budgets of a month and what was spent");
        list->alias("ls");
        list->add_option("--month,-m", o->month, "Month YYYY-MM (default: this month)");
        list->add_flag("--all", o->all, "List every budget with the month it starts");
        add_scope_options(*list, *o);
        list->callback([&context, o] {
            if (o->all) {
                const auto entries = app::BudgetService(context.database()).list();
                if (o->format == "csv") {
                    core::write_csv_row(context.out, {"category", "amount", "valid_from"});
                    for (const auto& e : entries) {
                        core::write_csv_row(context.out, {e.category, csv_amount(e.amount),
                                                          app::format_month(e.valid_from)});
                    }
                    return;
                }
                Table table({{"Category"}, {"Per month", Align::Right}, {"From"}});
                for (const auto& e : entries) {
                    table.add_row(
                        {e.category, format_amount(e.amount), app::format_month(e.valid_from)});
                }
                table.print(context.out);
                return;
            }
            const auto month = month_argument(o->month);
            const auto statuses =
                app::ReportService(context.database()).budget_status(month, scope_of(*o));
            if (o->format == "csv") {
                core::write_csv_row(context.out, {"month", "category", "budget", "spent",
                                                  "remaining", "percent", "status"});
                for (const auto& s : statuses) {
                    core::write_csv_row(context.out,
                                        {app::format_month(month), s.category, csv_amount(s.budget),
                                         csv_amount(s.spent), csv_amount(s.remaining()),
                                         std::to_string(s.percent), level_text(s.level)});
                }
                return;
            }
            if (statuses.empty()) {
                context.out << "No budgets. Set one with: finance budget set CATEGORY AMOUNT\n";
                return;
            }
            context.out << "Budgets for " << month_name(month) << "\n\n";
            print_budget_table(context, statuses);
        });
    }
}

// --- report -------------------------------------------------------------------------------

void print_overview(Context& context, const app::MonthOverview& o) {
    auto& out = context.out;
    const std::string before = short_month(o.month - std::chrono::months{1});
    out << month_name(o.month) << " (" << o.currency << ")\n\n";
    Table summary({{""}, {"Amount", Align::Right}, {before, Align::Right}});
    summary.add_row({"Income", format_amount(o.summary.income), format_amount(o.previous.income)});
    summary.add_row(
        {"Spending", format_amount(o.summary.expenses), format_amount(o.previous.expenses)});
    summary.add_row({"Net", format_amount(o.summary.net()), format_amount(o.previous.net())});
    summary.print(out);
    if (!o.transfers.is_zero() || o.uncategorized > 0) {
        out << '\n';
    }
    if (!o.transfers.is_zero()) {
        out << "Transfers between own accounts (not counted): " << format_amount(o.transfers)
            << '\n';
    }
    if (o.uncategorized > 0) {
        out << o.uncategorized
            << " uncategorised transaction(s); see: finance tx list --uncategorized\n";
    }

    const auto categories = [&](const char* title, const std::vector<app::CategoryTotal>& list) {
        if (list.empty()) {
            return;
        }
        std::int64_t max = 0;
        for (const auto& c : list) {
            max = std::max(max, magnitude(c.total));
        }
        out << '\n' << title << '\n';
        Table table({{"Category"},
                     {"Amount", Align::Right},
                     {"Share", Align::Right},
                     {before, Align::Right},
                     {""}});
        for (const auto& c : list) {
            table.add_row({c.name, format_amount(c.total), std::to_string(c.share) + " %",
                           format_amount(c.previous), bar(magnitude(c.total), max, 24)});
        }
        table.print(out);
    };
    categories("Spending by category", o.expenses);
    categories("Income by category", o.income);

    if (!o.budgets.empty()) {
        out << "\nBudgets\n";
        print_budget_table(context, o.budgets);
    }
}

void register_report_commands(CLI::App& app, Context& context) {
    struct Options : ScopeOptions {
        std::string month;
    };
    auto o = std::make_shared<Options>();
    auto* report =
        app.add_subcommand("report", "Month overview (default), top categories or 12-month trend");
    report->add_option("--month,-m", o->month, "Month YYYY-MM (default: this month)");
    add_scope_options(*report, *o);
    report->require_subcommand(0, 1);

    // top
    struct TopOptions : ScopeOptions {
        std::string month, from, to;
        int year = 0;
        std::size_t limit = 10;
    };
    auto t = std::make_shared<TopOptions>();
    auto* top = report->add_subcommand("top", "Categories with the most spending");
    top->add_option("--month,-m", t->month, "One month YYYY-MM (default: this month)");
    top->add_option("--from", t->from, "First month YYYY-MM");
    top->add_option("--to", t->to, "Last month YYYY-MM");
    top->add_option("--year,-y", t->year, "A calendar year, e.g. 2026");
    top->add_option("--limit,-l", t->limit, "How many categories (0 = all)");
    add_scope_options(*top, *t);
    top->callback([&context, t] {
        app::Month from = month_argument(t->month);
        app::Month to = from;
        if (t->year != 0) {
            from = std::chrono::year{t->year} / std::chrono::January;
            to = std::chrono::year{t->year} / std::chrono::December;
        } else if (!t->from.empty() || !t->to.empty()) {
            from = month_argument(t->from.empty() ? t->to : t->from);
            to = month_argument(t->to.empty() ? t->from : t->to);
        }
        const auto list =
            app::ReportService(context.database()).top_categories(from, to, t->limit, scope_of(*t));
        if (t->format == "csv") {
            core::write_csv_row(context.out, {"category", "amount", "share_percent", "count"});
            for (const auto& c : list) {
                core::write_csv_row(context.out,
                                    {c.name, csv_amount(c.total), std::to_string(c.share),
                                     std::to_string(c.count)});
            }
            return;
        }
        context.out << "Top spending, " << app::format_month(from)
                    << (from == to ? "" : " to " + app::format_month(to)) << "\n\n";
        if (list.empty()) {
            context.out << "No spending in this period.\n";
            return;
        }
        const std::int64_t max = magnitude(list.front().total);
        Table table({{"#", Align::Right},
                     {"Category"},
                     {"Amount", Align::Right},
                     {"Share", Align::Right},
                     {"Count", Align::Right},
                     {""}});
        int rank = 0;
        for (const auto& c : list) {
            table.add_row({std::to_string(++rank), c.name, format_amount(c.total),
                           std::to_string(c.share) + " %", std::to_string(c.count),
                           bar(magnitude(c.total), max, 30)});
        }
        table.print(context.out);
    });

    // trend
    struct TrendOptions : ScopeOptions {
        std::string to;
        int months = 12;
    };
    auto r = std::make_shared<TrendOptions>();
    auto* trend = report->add_subcommand("trend", "Income and spending per month");
    trend->add_option("--to", r->to, "Last month YYYY-MM (default: this month)");
    trend->add_option("--months,-n", r->months, "Number of months (default 12)");
    add_scope_options(*trend, *r);
    trend->callback([&context, r] {
        const auto rows = app::ReportService(context.database())
                              .trend(month_argument(r->to), r->months, scope_of(*r));
        if (r->format == "csv") {
            core::write_csv_row(context.out, {"month", "income", "spending", "net"});
            for (const auto& m : rows) {
                core::write_csv_row(context.out,
                                    {app::format_month(m.month), csv_amount(m.summary.income),
                                     csv_amount(m.summary.expenses), csv_amount(m.summary.net())});
            }
            return;
        }
        std::int64_t max = 0;
        for (const auto& m : rows) {
            max = std::max({max, magnitude(m.summary.income), magnitude(m.summary.expenses)});
        }
        Table table({{"Month"},
                     {"Income", Align::Right},
                     {"Spending", Align::Right},
                     {"Net", Align::Right},
                     {"in"},
                     {"out"}});
        core::Money income, expenses;
        for (const auto& m : rows) {
            table.add_row({app::format_month(m.month), format_amount(m.summary.income),
                           format_amount(m.summary.expenses), format_amount(m.summary.net()),
                           bar(magnitude(m.summary.income), max, 18),
                           bar(magnitude(m.summary.expenses), max, 18)});
            income += m.summary.income;
            expenses += m.summary.expenses;
        }
        table.print(context.out);
        const auto count = static_cast<std::int64_t>(rows.size());
        context.out << "\nAverage per month: income "
                    << format_amount(core::Money::from_cents(income.cents() / count))
                    << ", spending "
                    << format_amount(core::Money::from_cents(expenses.cents() / count)) << ", net "
                    << format_amount(core::Money::from_cents((income + expenses).cents() / count))
                    << '\n';
    });

    report->callback([&context, o, report] {
        if (!report->get_subcommands().empty()) {
            return;
        }
        const auto overview = app::ReportService(context.database())
                                  .month_overview(month_argument(o->month), scope_of(*o));
        if (o->format == "csv") {
            core::write_csv_row(context.out, {"type", "category", "amount", "count",
                                              "share_percent", "previous_month"});
            core::write_csv_row(context.out,
                                {"total", "income", csv_amount(overview.summary.income), "", "",
                                 csv_amount(overview.previous.income)});
            core::write_csv_row(context.out,
                                {"total", "spending", csv_amount(overview.summary.expenses), "", "",
                                 csv_amount(overview.previous.expenses)});
            core::write_csv_row(context.out, {"total", "net", csv_amount(overview.summary.net()),
                                              "", "", csv_amount(overview.previous.net())});
            for (const auto* list : {&overview.income, &overview.expenses}) {
                for (const auto& c : *list) {
                    core::write_csv_row(context.out,
                                        {list == &overview.income ? "income" : "spending", c.name,
                                         csv_amount(c.total), std::to_string(c.count),
                                         std::to_string(c.share), csv_amount(c.previous)});
                }
            }
            return;
        }
        print_overview(context, overview);
    });
}

} // namespace

void print_budget_warnings(Context& context, const std::set<app::Month>& months,
                           std::optional<core::Id> only_category) {
    app::ReportService reports(context.database());
    for (const auto month : months) {
        for (const auto& w : reports.budget_warnings(month)) {
            if (only_category && w.category_id != *only_category) {
                continue;
            }
            context.out << (w.level == app::BudgetLevel::Exceeded ? "Budget exceeded: "
                                                                  : "Budget warning: ")
                        << w.category << " " << w.percent << " % used in "
                        << app::format_month(month) << " (" << format_amount(w.spent) << " of "
                        << format_amount(w.budget) << ")\n";
        }
    }
}

void register_report_and_budget_commands(CLI::App& app, Context& context) {
    register_budget_commands(app, context);
    register_report_commands(app, context);
}

} // namespace finance::cli
