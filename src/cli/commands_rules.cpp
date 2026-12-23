#include "context.hpp"
#include "table.hpp"
#include <finance/app/errors.hpp>
#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>

#include <map>
#include <memory>

namespace finance::cli {

namespace {

struct Names {
    std::map<core::Id, std::string> accounts;
    std::map<core::Id, std::string> categories;

    explicit Names(app::Ledger& ledger) {
        for (const auto& a : ledger.accounts()) {
            accounts[a.id] = a.name;
        }
        for (const auto& c : ledger.categories()) {
            categories[c.id] = c.name;
        }
    }
    [[nodiscard]] std::string category(const std::optional<core::Id>& id) const {
        if (!id) {
            return "";
        }
        const auto it = categories.find(*id);
        return it == categories.end() ? "?" : it->second;
    }
};

std::string amount_range(const core::Rule& rule) {
    if (rule.min_amount && rule.max_amount) {
        return format_amount(*rule.min_amount) + " .. " + format_amount(*rule.max_amount);
    }
    if (rule.min_amount) {
        return ">= " + format_amount(*rule.min_amount);
    }
    if (rule.max_amount) {
        return "<= " + format_amount(*rule.max_amount);
    }
    return "";
}

std::string describe(const core::Rule& rule, const Names& names) {
    std::string text = std::string(core::to_string(rule.field)) + " " +
                       std::string(core::to_string(rule.match)) + " \"" + rule.pattern + "\"";
    if (const auto range = amount_range(rule); !range.empty()) {
        text += ", amount " + range;
    }
    if (rule.account_id) {
        const auto it = names.accounts.find(*rule.account_id);
        text += ", account " + (it == names.accounts.end() ? std::string("?") : it->second);
    }
    return text + " -> " + names.category(rule.category_id);
}

void print_changes(Context& context, const app::RecategorizeReport& report, bool verbose,
                   bool dry_run) {
    auto& out = context.out;
    if (report.changes.empty()) {
        out << "No automatic categories " << (dry_run ? "would change" : "changed") << ".\n";
    } else {
        out << report.changes.size() << " transaction(s) " << (dry_run ? "would be" : "were")
            << " re-categorised.\n";
    }
    if (verbose && !report.changes.empty()) {
        const Names names(context.ledger());
        Table table({{"ID", Align::Right},
                     {"Date"},
                     {"Amount", Align::Right},
                     {"Payee"},
                     {"From"},
                     {"To"}});
        for (const auto& change : report.changes) {
            const auto& t = change.before;
            table.add_row({std::to_string(t.id), core::format_iso_date(t.booking_date),
                           format_amount(t.amount),
                           core::utf8_truncate(core::display_payee(t.payee), 30),
                           t.category_id ? names.category(t.category_id) : "-",
                           change.category_id ? names.category(change.category_id) : "-"});
        }
        table.print(out);
    }
    if (dry_run) {
        out << "Dry run: nothing was saved.\n";
    }
}

/// Options shared by add, test and edit.
struct MatchOptions {
    std::string field;
    std::string match;
    std::optional<std::string> min;
    std::optional<std::string> max;
    std::optional<std::string> account;
};

void add_match_options(CLI::App& command, MatchOptions& o) {
    command.add_option("--field,-f", o.field, "Where to look: payee, purpose or any")
        ->check(CLI::IsMember({"any", "payee", "purpose"}, CLI::ignore_case));
    command.add_option("--match,-m", o.match, "contains, equals or regex")
        ->check(CLI::IsMember({"contains", "equals", "regex"}, CLI::ignore_case));
    command.add_option("--min", o.min, "Smallest signed amount, e.g. --min=-50 (inclusive)");
    command.add_option("--max", o.max,
                       "Largest signed amount; --max=-100 means spending 100 or more");
    command.add_option("--account,-a", o.account, "Only transactions of this account");
}

app::RuleSpec to_spec(const MatchOptions& o) {
    app::RuleSpec spec;
    if (!o.field.empty()) {
        spec.field = core::parse_rule_field(o.field).value_or(core::RuleField::Any);
    }
    if (!o.match.empty()) {
        spec.match = core::parse_match_type(o.match).value_or(core::MatchType::Contains);
    }
    if (o.min) {
        spec.min_amount = parse_amount_argument(*o.min);
    }
    if (o.max) {
        spec.max_amount = parse_amount_argument(*o.max);
    }
    spec.account = o.account.value_or("");
    return spec;
}

void register_add(CLI::App& rule, Context& context) {
    struct Options : MatchOptions {
        std::string pattern, category;
        int priority = 100;
        bool disabled = false, dry_run = false, verbose = false;
    };
    auto o = std::make_shared<Options>();
    auto* add = rule.add_subcommand(
        "add", "Add a rule, e.g. finance rule add REWE Groceries (applies immediately)");
    add->add_option("pattern", o->pattern, "Text to look for (case-insensitive)")->required();
    add->add_option("category", o->category, "Category to assign")->required();
    add_match_options(*add, *o);
    add->add_option("--priority", o->priority, "Lower numbers are tried first (default 100)");
    add->add_flag("--disabled", o->disabled, "Save the rule without using it yet");
    add->add_flag("--dry-run,-n", o->dry_run, "Show what would change without saving");
    add->add_flag("--verbose,-v", o->verbose, "List the re-categorised transactions");
    add->callback([&context, o] {
        auto spec = to_spec(*o);
        spec.pattern = o->pattern;
        spec.category = o->category;
        spec.priority = o->priority;
        spec.enabled = !o->disabled;
        const auto result = context.rules().add(spec, o->dry_run);
        const Names names(context.ledger());
        context.out << (o->dry_run ? "Would create" : "Created") << " rule #" << result.rule.id
                    << ": " << describe(result.rule, names) << '\n';
        print_changes(context, result.applied, o->verbose, o->dry_run);
    });
}

void register_edit(CLI::App& rule, Context& context) {
    struct Options : MatchOptions {
        core::Id id = 0;
        std::optional<std::string> pattern, category;
        std::optional<int> priority;
        bool no_min = false, no_max = false, any_account = false;
        bool enable = false, disable = false, dry_run = false, verbose = false;
    };
    auto o = std::make_shared<Options>();
    auto* edit = rule.add_subcommand("edit", "Change a rule (re-categorises immediately)");
    edit->add_option("id", o->id, "Rule id")->required();
    edit->add_option("--pattern", o->pattern, "New pattern");
    edit->add_option("--category,-c", o->category, "New category");
    add_match_options(*edit, *o);
    edit->add_flag("--no-min", o->no_min, "Remove the minimum amount");
    edit->add_flag("--no-max", o->no_max, "Remove the maximum amount");
    edit->add_flag("--any-account", o->any_account, "Remove the account restriction");
    edit->add_option("--priority", o->priority, "Lower numbers are tried first");
    auto* enable = edit->add_flag("--enable", o->enable, "Use the rule");
    edit->add_flag("--disable", o->disable, "Keep the rule but stop using it")->excludes(enable);
    edit->add_flag("--dry-run,-n", o->dry_run, "Show what would change without saving");
    edit->add_flag("--verbose,-v", o->verbose, "List the re-categorised transactions");
    edit->callback([&context, o] {
        app::RulePatch patch;
        patch.pattern = o->pattern;
        patch.category = o->category;
        if (!o->field.empty()) {
            patch.field = core::parse_rule_field(o->field);
        }
        if (!o->match.empty()) {
            patch.match = core::parse_match_type(o->match);
        }
        if (o->min) {
            patch.min_amount = parse_amount_argument(*o->min);
        }
        if (o->max) {
            patch.max_amount = parse_amount_argument(*o->max);
        }
        patch.clear_min_amount = o->no_min;
        patch.clear_max_amount = o->no_max;
        patch.account = o->account;
        patch.clear_account = o->any_account;
        patch.priority = o->priority;
        if (o->enable || o->disable) {
            patch.enabled = o->enable;
        }
        if (!patch.pattern && !patch.category && !patch.field && !patch.match &&
            !patch.min_amount && !patch.max_amount && !patch.clear_min_amount &&
            !patch.clear_max_amount && !patch.account && !patch.clear_account && !patch.priority &&
            !patch.enabled) {
            throw app::UserError("nothing to change; see finance rule edit --help");
        }
        const auto result = context.rules().update(o->id, patch, o->dry_run);
        const Names names(context.ledger());
        context.out << (o->dry_run ? "Would update" : "Updated") << " rule #" << result.rule.id
                    << ": " << describe(result.rule, names)
                    << (result.rule.enabled ? "" : " (disabled)") << '\n';
        print_changes(context, result.applied, o->verbose, o->dry_run);
    });
}

} // namespace

void register_rule_commands(CLI::App& app, Context& context) {
    auto* rule = app.add_subcommand("rule", "Rules that categorise transactions automatically");
    rule->alias("rules");
    rule->require_subcommand(1);

    register_add(*rule, context);
    register_edit(*rule, context);

    auto* list = rule->add_subcommand("list", "List rules in the order they are tried");
    list->alias("ls");
    list->callback([&context] {
        const auto rules = context.rules().list();
        if (rules.empty()) {
            context.out << "No rules yet. Add one with: finance rule add PATTERN CATEGORY\n"
                           "Ideas: finance rule suggest\n";
            return;
        }
        const auto usage = context.rules().usage_counts();
        const Names names(context.ledger());
        Table table({{"ID", Align::Right},
                     {"Prio", Align::Right},
                     {"On"},
                     {"Field"},
                     {"Match"},
                     {"Pattern"},
                     {"Amount"},
                     {"Account"},
                     {"Category"},
                     {"Uses", Align::Right}});
        for (const auto& r : rules) {
            const auto used = usage.find(r.id);
            table.add_row({std::to_string(r.id), std::to_string(r.priority),
                           r.enabled ? "yes" : "no", std::string(core::to_string(r.field)),
                           std::string(core::to_string(r.match)),
                           core::utf8_truncate(r.pattern, 30), amount_range(r),
                           r.account_id ? names.accounts.at(*r.account_id) : "",
                           names.category(r.category_id),
                           std::to_string(used == usage.end() ? 0 : used->second)});
        }
        table.print(context.out);
    });

    {
        struct Options {
            core::Id id = 0;
            bool dry_run = false, verbose = false;
        };
        auto o = std::make_shared<Options>();
        auto* remove = rule->add_subcommand(
            "delete", "Delete a rule; its transactions are re-categorised without it");
        remove->alias("rm");
        remove->add_option("id", o->id, "Rule id")->required();
        remove->add_flag("--dry-run,-n", o->dry_run, "Show what would change without saving");
        remove->add_flag("--verbose,-v", o->verbose, "List the re-categorised transactions");
        remove->callback([&context, o] {
            const Names names(context.ledger());
            const auto result = context.rules().remove(o->id, o->dry_run);
            context.out << (o->dry_run ? "Would delete" : "Deleted") << " rule #" << result.rule.id
                        << ": " << describe(result.rule, names) << '\n';
            print_changes(context, result.applied, o->verbose, o->dry_run);
        });
    }

    {
        struct Options : MatchOptions {
            std::string pattern;
            std::size_t limit = 20;
        };
        auto o = std::make_shared<Options>();
        auto* test = rule->add_subcommand(
            "test", "Show which transactions a pattern would match, without saving a rule");
        test->add_option("pattern", o->pattern, "Text to look for")->required();
        add_match_options(*test, *o);
        test->add_option("--limit,-l", o->limit, "Show at most this many (0 = all)");
        test->callback([&context, o] {
            auto spec = to_spec(*o);
            spec.pattern = o->pattern;
            const auto all = context.rules().preview(spec);
            if (all.empty()) {
                context.out << "No transactions match.\n";
                return;
            }
            const Names names(context.ledger());
            Table table({{"ID", Align::Right},
                         {"Date"},
                         {"Amount", Align::Right},
                         {"Payee"},
                         {"Purpose"},
                         {"Category"}});
            for (std::size_t i = 0; i < all.size() && (o->limit == 0 || i < o->limit); ++i) {
                const auto& t = all[i];
                std::string category = names.category(t.category_id);
                if (t.category_source == core::CategorySource::Manual) {
                    category += " (manual)";
                }
                table.add_row({std::to_string(t.id), core::format_iso_date(t.booking_date),
                               format_amount(t.amount),
                               core::utf8_truncate(core::display_payee(t.payee), 28),
                               core::utf8_truncate(t.purpose, 36), category});
            }
            table.print(context.out);
            context.out << '\n' << all.size() << " transaction(s) match";
            if (o->limit != 0 && all.size() > o->limit) {
                context.out << " (showing " << o->limit << ")";
            }
            context.out << ".\n";
        });
    }

    {
        struct Options {
            bool dry_run = false, verbose = false;
        };
        auto o = std::make_shared<Options>();
        auto* apply = rule->add_subcommand(
            "apply", "Re-run categorisation on all transactions not categorised by hand");
        apply->add_flag("--dry-run,-n", o->dry_run, "Show what would change without saving");
        apply->add_flag("--verbose,-v", o->verbose, "List the re-categorised transactions");
        apply->callback([&context, o] {
            const auto report = context.rules().apply(o->dry_run);
            context.out << "Checked " << report.examined << " transaction(s).\n";
            print_changes(context, report, o->verbose, o->dry_run);
        });
    }

    {
        auto limit = std::make_shared<std::size_t>(10);
        auto* suggest = rule->add_subcommand(
            "suggest", "Most frequent payees among uncategorised transactions");
        suggest->add_option("--limit,-l", *limit, "How many to show");
        suggest->callback([&context, limit] {
            const auto suggestions = context.rules().suggest(*limit);
            if (suggestions.empty()) {
                context.out << "Nothing uncategorised.\n";
                return;
            }
            Table table({{"Payee"}, {"Count", Align::Right}, {"Total", Align::Right}});
            for (const auto& s : suggestions) {
                table.add_row({core::utf8_truncate(s.payee, 40), std::to_string(s.count),
                               format_amount(s.total)});
            }
            table.print(context.out);
            context.out << "\nCreate a rule with: finance rule add \"" << suggestions.front().payee
                        << "\" CATEGORY\n";
        });
    }
}

} // namespace finance::cli
