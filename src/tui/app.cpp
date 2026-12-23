#include <finance/core/text.hpp>
#include <finance/core/version.hpp>
#include <finance/tui/app.hpp>
#include <finance/tui/components.hpp>
#include <finance/tui/models.hpp>

#include <ftxui/component/app.hpp>
#include <ftxui/component/component.hpp>
#include <ftxui/component/component_base.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace finance::tui {

namespace {

using namespace ftxui;

// --- Small helpers ------------------------------------------------------------------------

/// Passes events to its child, then runs `after` (e.g. to react to a changed dropdown).
class AfterEvent : public ComponentBase {
public:
    AfterEvent(Component child, std::function<void()> after) : after_(std::move(after)) {
        Add(std::move(child));
    }
    bool OnEvent(Event event) override {
        const bool handled = ComponentBase::OnEvent(event);
        after_();
        return handled;
    }

private:
    std::function<void()> after_;
};

Component after_event(Component child, std::function<void()> after) {
    return Make<AfterEvent>(std::move(child), std::move(after));
}

/// A scrolling list of pre-formatted lines. Unlike ftxui::Menu it stays focusable when it is
/// empty, so its key bindings (n = new, ...) keep working on an empty tab.
class ListBase : public ComponentBase {
public:
    using LineRenderer = std::function<Element(int index, bool selected, bool focused)>;

    ListBase(const std::vector<std::string>* lines, int* selected, LineRenderer render_line,
             std::function<void()> on_enter)
        : lines_(lines), selected_(selected), render_line_(std::move(render_line)),
          on_enter_(std::move(on_enter)) {}

    Element OnRender() override {
        clamp();
        const bool focused = Focused();
        Elements rows;
        for (int i = 0; i < static_cast<int>(lines_->size()); ++i) {
            auto row = render_line_(i, i == *selected_, focused);
            rows.push_back(i == *selected_ ? row | ftxui::focus : row);
        }
        return vbox(std::move(rows));
    }

    bool OnEvent(Event event) override {
        if (!Focused() || event.is_mouse()) {
            return false;
        }
        const int count = static_cast<int>(lines_->size());
        const int before = *selected_;
        if (event == Event::ArrowUp || event == Event::Character('k')) {
            --*selected_;
        } else if (event == Event::ArrowDown || event == Event::Character('j')) {
            ++*selected_;
        } else if (event == Event::PageUp) {
            *selected_ -= 10;
        } else if (event == Event::PageDown) {
            *selected_ += 10;
        } else if (event == Event::Home) {
            *selected_ = 0;
        } else if (event == Event::End) {
            *selected_ = count - 1;
        } else if (event == Event::Return) {
            if (count > 0 && on_enter_) {
                on_enter_();
            }
            return true;
        } else {
            return false;
        }
        clamp();
        return *selected_ != before || count > 0;
    }

    bool Focusable() const override { return true; }

private:
    void clamp() {
        const int count = static_cast<int>(lines_->size());
        *selected_ = count == 0 ? 0 : std::clamp(*selected_, 0, count - 1);
    }

    const std::vector<std::string>* lines_;
    int* selected_;
    LineRenderer render_line_;
    std::function<void()> on_enter_;
};

Component list_view(const std::vector<std::string>* lines, int* selected,
                    ListBase::LineRenderer render_line, std::function<void()> on_enter) {
    return Make<ListBase>(lines, selected, std::move(render_line), std::move(on_enter));
}

Element highlight(Element element, bool selected, bool focused) {
    if (selected && focused) {
        return element | inverted;
    }
    return selected ? element | bold : element;
}

InputOption line_input(std::string placeholder, std::function<void()> on_change = {},
                       std::function<void()> on_enter = {}) {
    InputOption option = InputOption::Default();
    option.multiline = false;
    option.placeholder = std::move(placeholder);
    if (on_change) {
        option.on_change = std::move(on_change);
    }
    if (on_enter) {
        option.on_enter = std::move(on_enter);
    }
    return option;
}

Component button(std::string label, std::function<void()> action) {
    return Button(std::move(label), std::move(action), ButtonOption::Ascii());
}

Element status_line(const Status& status) {
    if (status.text.empty()) {
        return text(" ");
    }
    return text(" " + status.text) | color(status.error ? Color::Red : Color::Green);
}

Element labelled(const std::string& label, Element element) {
    return hbox({text(label) | size(WIDTH, EQUAL, 14), std::move(element) | flex});
}

Element dialog(const std::string& title, Element body) {
    return window(text(" " + title + " ") | bold, std::move(body)) | size(WIDTH, GREATER_THAN, 60) |
           clear_under | center;
}

/// Closes a modal on Escape.
ComponentDecorator closes_on_escape(bool* shown) {
    return CatchEvent([shown](const Event& event) {
        if (event == Event::Escape) {
            *shown = false;
            return true;
        }
        return false;
    });
}

// --- Shared state -------------------------------------------------------------------------

struct State {
    State(storage::Database& db, std::function<void()> quit_action)
        : tx(db), form(db), wizard(db), rules(db), reports(db), recurring(db),
          quit(std::move(quit_action)) {}

    TransactionListModel tx;
    TransactionForm form;
    ImportWizard wizard;
    RulesModel rules;
    ReportsModel reports;
    RecurringModel recurring;
    std::function<void()> quit;

    int tab = 0;
    bool show_help = false;

    // Transactions
    bool show_form = false;
    bool show_picker = false;
    bool show_delete = false;
    std::string picker_filter;
    std::vector<std::string> picker_entries;
    int picker_selected = 0;

    // Import
    int wizard_step = 0;

    // Rules
    bool show_rule_form = false;
    bool show_rule_delete = false;

    // Reports
    bool show_budget = false;

    // Recurring
    bool show_recurring_form = false;
    bool show_recurring_delete = false;

    void switch_tab(int index) {
        tab = index;
        if (index == 0) {
            tx.reload();
        } else if (index == 1) {
            wizard.reload_choices();
        } else if (index == 2) {
            rules.reload();
        } else if (index == 3) {
            reports.reload();
        } else {
            recurring.reload();
        }
    }

    void refresh_picker() {
        picker_entries.clear();
        for (const auto& name : tx.categories()) {
            if (core::find_folded(name, core::trim(picker_filter)) != std::string_view::npos) {
                picker_entries.push_back(name);
            }
        }
        picker_selected = 0;
    }

    [[nodiscard]] const Status& current_status() const {
        switch (tab) {
        case 0:
            return tx.status;
        case 1:
            return wizard.status;
        case 2:
            return rules.status;
        case 3:
            return reports.status;
        default:
            return recurring.status;
        }
    }

    /// Keys shared by the lists (never by inputs, so typing is not affected).
    bool global_key(const Event& event) {
        if (event == Event::Character('q')) {
            quit();
            return true;
        }
        if (event == Event::Character('?')) {
            show_help = true;
            return true;
        }
        for (int i = 0; i < 5; ++i) {
            if (event == Event::Character(static_cast<char>('1' + i))) {
                switch_tab(i);
                return true;
            }
        }
        return false;
    }
};

// --- Transactions tab -----------------------------------------------------------------------

Component transaction_form(const std::shared_ptr<State>& s) {
    auto& f = s->form;
    auto save = [s] {
        if (const auto id = s->form.save()) {
            s->show_form = false;
            s->tx.status = s->form.status;
            s->tx.reload();
            const auto& rows = s->tx.rows();
            const auto it =
                std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.id == *id; });
            if (it != rows.end()) {
                s->tx.selected = static_cast<int>(it - rows.begin());
            }
        }
    };
    auto date = Input(&f.date, line_input("YYYY-MM-DD", {}, save));
    auto amount = Input(&f.amount, line_input("-12.50 (negative = money out)", {}, save));
    auto payee = Input(&f.payee, line_input("payee", {}, save));
    auto purpose = Input(&f.purpose, line_input("purpose", {}, save));
    auto notes = Input(&f.notes, line_input("private notes", {}, save));
    auto account = Dropdown(&f.account_choices(), &f.account_index);
    auto category = Dropdown(&f.category_choices(), &f.category_index);
    auto buttons = Container::Horizontal(
        {button("Save", save), button("Cancel", [s] { s->show_form = false; })});
    auto form =
        Container::Vertical({date, amount, payee, purpose, notes, account, category, buttons});

    return Renderer(form,
                    [s, date, amount, payee, purpose, notes, account, category, buttons] {
                        return dialog(s->form.editing() ? "Edit transaction" : "New transaction",
                                      vbox({
                                          labelled("Date", date->Render()),
                                          labelled("Amount", amount->Render()),
                                          labelled("Payee", payee->Render()),
                                          labelled("Purpose", purpose->Render()),
                                          labelled("Notes", notes->Render()),
                                          labelled("Account", account->Render()),
                                          labelled("Category", category->Render()),
                                          separator(),
                                          hbox({buttons->Render(), filler(),
                                                text("Enter save  Esc cancel") | dim}),
                                          status_line(s->form.status),
                                      }));
                    }) |
           closes_on_escape(&s->show_form);
}

Component category_picker(const std::shared_ptr<State>& s) {
    auto assign = [s] {
        if (s->picker_entries.empty()) {
            return;
        }
        const auto name = s->picker_entries[static_cast<std::size_t>(s->picker_selected)];
        s->show_picker = false;
        s->tx.assign_category(name);
    };
    auto filter = Input(&s->picker_filter,
                        line_input("type to filter", [s] { s->refresh_picker(); }, assign));
    MenuOption option = MenuOption::Vertical();
    option.entries = &s->picker_entries;
    option.selected = &s->picker_selected;
    option.on_enter = assign;
    auto menu = Menu(option);
    auto picker = Container::Vertical({filter, menu});
    return Renderer(picker,
                    [s, filter, menu] {
                        return dialog("Category",
                                      vbox({
                                          filter->Render(),
                                          separator(),
                                          menu->Render() | vscroll_indicator | yframe |
                                              size(HEIGHT, LESS_THAN, 16),
                                          separator(),
                                          text("Enter assign (by hand)  Esc cancel") | dim,
                                      }));
                    }) |
           closes_on_escape(&s->show_picker);
}

Component delete_dialog(const std::shared_ptr<State>& s) {
    auto buttons = Container::Horizontal({
        button("Delete",
               [s] {
                   s->show_delete = false;
                   s->tx.remove_selected();
               }),
        button("Keep", [s] { s->show_delete = false; }),
    });
    return Renderer(buttons,
                    [s, buttons] {
                        std::string what = "the selected transaction";
                        const auto& rows = s->tx.rows();
                        const auto index = static_cast<std::size_t>(s->tx.selected);
                        if (index < rows.size()) {
                            what = rows[index].date + "  " + rows[index].amount + "  " +
                                   rows[index].payee;
                        }
                        return dialog("Delete transaction?",
                                      vbox({text(what), separator(), buttons->Render()}));
                    }) |
           closes_on_escape(&s->show_delete);
}

Component transactions_tab(const std::shared_ptr<State>& s) {
    auto& tx = s->tx;
    auto search =
        Input(&tx.search, line_input("search payee, purpose, notes", [s] { s->tx.reload(); }));
    auto month = Input(&tx.month, line_input("YYYY-MM", [s] {
        const auto value = core::trim(s->tx.month);
        if (value.empty() || value.size() == 7) {
            s->tx.reload();
        }
    }));
    auto account = Dropdown(&tx.account_choices(), &tx.account_index);
    auto category = Dropdown(&tx.category_filter_choices(), &tx.category_index);
    auto filters = Container::Horizontal({search, account, category, month});
    auto last = std::make_shared<std::pair<int, int>>(tx.account_index, tx.category_index);
    auto watched_filters = after_event(filters, [s, last] {
        const std::pair<int, int> now{s->tx.account_index, s->tx.category_index};
        if (now != *last) {
            *last = now;
            s->tx.reload();
        }
    });

    auto list = list_view(
        &tx.lines(), &tx.selected,
        [s](int index, bool selected, bool focused) {
            const auto i = static_cast<std::size_t>(index);
            auto element = text(s->tx.lines()[i]);
            const auto& row = s->tx.rows()[i];
            if (!row.negative) {
                element |= color(Color::Green); // money in
            } else if (row.category.empty()) {
                element |= color(Color::Yellow); // needs a category
            }
            return highlight(element, selected, focused);
        },
        [s] {
            if (const auto id = s->tx.selected_id(); id && s->form.start_edit(*id)) {
                s->show_form = true;
            }
        });
    list |= CatchEvent([s, search](const Event& event) {
        auto& model = s->tx;
        if (event == Event::Character('/')) {
            search->TakeFocus();
            return true;
        }
        if (event == Event::Character('n')) {
            s->form.start_new();
            s->show_form = true;
            return true;
        }
        if (event == Event::Character('e')) {
            if (const auto id = model.selected_id(); id && s->form.start_edit(*id)) {
                s->show_form = true;
            }
            return true;
        }
        if (event == Event::Character('c')) {
            if (model.selected_id()) {
                s->picker_filter.clear();
                s->refresh_picker();
                s->show_picker = true;
            }
            return true;
        }
        if (event == Event::Character('a')) {
            model.automatic_category();
            return true;
        }
        if (event == Event::Character('d') || event == Event::Delete) {
            if (model.selected_id()) {
                s->show_delete = true;
            }
            return true;
        }
        if (event == Event::Character('u')) {
            model.category_index = model.category_index == 1 ? 0 : 1;
            model.reload();
            return true;
        }
        if (event == Event::Character('r')) {
            model.reload();
            return true;
        }
        return s->global_key(event);
    });

    auto body = Container::Vertical({watched_filters, list});
    list->TakeFocus();
    auto tab = Renderer(body, [s, search, account, category, month, list] {
        return vbox({
            hbox({text(" Search ") | dim, search->Render() | size(WIDTH, EQUAL, 28), text("  "),
                  account->Render(), text("  "), category->Render(), text("  Month ") | dim,
                  month->Render() | size(WIDTH, EQUAL, 9)}),
            separator(),
            text(std::string("Date        ") + "    Amount  " + "Payee                     " +
                 "Category            Purpose") |
                dim,
            s->tx.rows().empty() ? text("No transactions. Press n to add one, or import a "
                                        "bank export on tab 2.") |
                                       dim | flex
                                 : list->Render() | vscroll_indicator | yframe | flex,
            separator(),
            hbox({text(s->tx.summary()), filler(),
                  text("Enter/e edit  n new  c category  a auto  d delete  u uncategorised  "
                       "/ search  ? help") |
                      dim}),
        });
    });

    tab |= Modal(transaction_form(s), &s->show_form);
    tab |= Modal(category_picker(s), &s->show_picker);
    tab |= Modal(delete_dialog(s), &s->show_delete);
    return tab;
}

// --- Import tab -----------------------------------------------------------------------------

Component import_tab(const std::shared_ptr<State>& s) {
    auto sync = [s] { s->wizard_step = static_cast<int>(s->wizard.step()); };
    auto preview = [s, sync] {
        s->wizard.preview();
        sync();
    };

    // Step 1: choose
    auto path = Input(&s->wizard.path,
                      line_input("path of the CSV file (drag it into the terminal)", {}, preview));
    auto profile = Dropdown(&s->wizard.profile_choices(), &s->wizard.profile_index);
    auto account = Dropdown(&s->wizard.account_choices(), &s->wizard.account_index);
    auto choose_buttons = Container::Horizontal({button("Preview", preview)});
    auto choose_body = Container::Vertical({path, profile, account, choose_buttons});
    auto choose = Renderer(choose_body, [s, path, profile, account, choose_buttons] {
        return vbox({
            text("Import a bank CSV export. Nothing is saved until you confirm.") | dim,
            separator(),
            labelled("File", path->Render()),
            labelled("Format", profile->Render()),
            labelled("Account", account->Render()),
            separator(),
            choose_buttons->Render(),
        });
    });
    // Step 2: preview
    auto preview_buttons = Container::Horizontal({
        button("Import",
               [s, sync] {
                   s->wizard.confirm();
                   sync();
               }),
        button("Back",
               [s, sync] {
                   s->wizard.back();
                   sync();
               }),
    });
    auto preview_view = Renderer(preview_buttons, [s, preview_buttons] {
        Elements lines;
        for (const auto& line : s->wizard.report_lines()) {
            lines.push_back(text(line));
        }
        Elements rows;
        if (const auto& report = s->wizard.report()) {
            for (const auto& r : report->results) {
                std::string outcome;
                switch (r.outcome) {
                case app::RowOutcome::Imported:
                    outcome = r.transfer ? "new (transfer)" : "new";
                    break;
                case app::RowOutcome::Duplicate:
                    outcome = "duplicate";
                    break;
                case app::RowOutcome::Pending:
                    outcome = "pending";
                    break;
                case app::RowOutcome::ZeroAmount:
                    outcome = "zero";
                    break;
                }
                auto line = text(
                    core::format_iso_date(r.row.booking_date) + "  " +
                    core::utf8_truncate(core::format_money(r.row.amount, s->wizard.numbers()), 12) +
                    "  " + core::utf8_truncate(r.payee, 30) + "  " + outcome);
                if (r.outcome != app::RowOutcome::Imported) {
                    line |= dim;
                }
                rows.push_back(line);
            }
        }
        return vbox({
            vbox(std::move(lines)),
            separator(),
            vbox(std::move(rows)) | vscroll_indicator | yframe | flex,
            separator(),
            preview_buttons->Render(),
        });
    });

    // Step 3: done
    auto done_buttons = Container::Horizontal({
        button("Show transactions",
               [s, sync] {
                   s->wizard.back();
                   sync();
                   s->switch_tab(0);
               }),
        button("Import another file",
               [s, sync] {
                   s->wizard.path.clear();
                   s->wizard.back();
                   sync();
               }),
    });
    auto done = Renderer(done_buttons, [s, done_buttons] {
        Elements lines;
        for (const auto& line : s->wizard.report_lines()) {
            lines.push_back(text(line));
        }
        return vbox({vbox(std::move(lines)), separator(), done_buttons->Render()});
    });

    return Container::Tab({choose, preview_view, done}, &s->wizard_step);
}

// --- Rules tab ------------------------------------------------------------------------------

Component rule_form(const std::shared_ptr<State>& s) {
    auto& r = s->rules;
    auto save = [s] {
        if (s->rules.save()) {
            s->show_rule_form = false;
        }
    };
    auto pattern = Input(&r.pattern, line_input("text to look for, e.g. REWE", {}, save));
    auto category = Dropdown(&r.category_choices(), &r.category_index);
    auto field = Toggle(&RulesModel::field_choices(), &r.field_index);
    auto match = Toggle(&RulesModel::match_choices(), &r.match_index);
    auto min = Input(&r.min_amount, line_input("e.g. -50 (optional)", {}, save));
    auto max = Input(&r.max_amount, line_input("e.g. -100 = spending of 100+", {}, save));
    auto priority = Input(&r.priority, line_input("100", {}, save));
    auto buttons = Container::Horizontal({
        button("Preview", [s] { s->rules.preview(); }),
        button("Save", save),
        button("Cancel", [s] { s->show_rule_form = false; }),
    });
    auto form = Container::Vertical({pattern, category, field, match, min, max, priority, buttons});
    return Renderer(form,
                    [s, pattern, category, field, match, min, max, priority, buttons] {
                        return dialog(s->rules.editing() ? "Edit rule" : "New rule",
                                      vbox({
                                          labelled("Pattern", pattern->Render()),
                                          labelled("Category", category->Render()),
                                          labelled("Look in", field->Render()),
                                          labelled("Match", match->Render()),
                                          labelled("Min amount", min->Render()),
                                          labelled("Max amount", max->Render()),
                                          labelled("Priority", priority->Render()),
                                          separator(),
                                          hbox({buttons->Render(), filler(),
                                                text("Enter save  Esc cancel") | dim}),
                                          status_line(s->rules.status),
                                      }));
                    }) |
           closes_on_escape(&s->show_rule_form);
}

Component rule_delete_dialog(const std::shared_ptr<State>& s) {
    auto buttons = Container::Horizontal({
        button("Delete",
               [s] {
                   s->show_rule_delete = false;
                   s->rules.remove_selected();
               }),
        button("Keep", [s] { s->show_rule_delete = false; }),
    });
    return Renderer(buttons,
                    [s, buttons] {
                        return dialog("Delete rule?",
                                      vbox({text("Its transactions are re-categorised without "
                                                 "it."),
                                            separator(), buttons->Render()}));
                    }) |
           closes_on_escape(&s->show_rule_delete);
}

Component rules_tab(const std::shared_ptr<State>& s) {
    auto list = list_view(
        &s->rules.lines(), &s->rules.selected,
        [s](int index, bool selected, bool focused) {
            const auto i = static_cast<std::size_t>(index);
            auto element = text(s->rules.lines()[i]);
            if (!s->rules.rules()[i].enabled) {
                element |= dim;
            }
            return highlight(element, selected, focused);
        },
        [s] {
            if (s->rules.start_edit()) {
                s->show_rule_form = true;
            }
        });
    list |= CatchEvent([s](const Event& event) {
        if (event == Event::Character('n')) {
            s->rules.start_new();
            s->show_rule_form = true;
            return true;
        }
        if (event == Event::Character('e')) {
            if (s->rules.start_edit()) {
                s->show_rule_form = true;
            }
            return true;
        }
        if (event == Event::Character('d') || event == Event::Delete) {
            if (!s->rules.rules().empty()) {
                s->show_rule_delete = true;
            }
            return true;
        }
        if (event == Event::Character(' ')) {
            s->rules.toggle_selected();
            return true;
        }
        return s->global_key(event);
    });

    auto tab = Renderer(list, [s, list] {
        return vbox({
            text("Rules are tried top to bottom (priority, then id); the first match wins. "
                 "Manual categories are never changed.") |
                dim,
            separator(),
            text("ID   Prio On   Field   Match    Pattern                   Amount              "
                 "Category            Uses") |
                dim,
            s->rules.rules().empty() ? text("No rules yet. Press n to add one.") | dim | flex
                                     : list->Render() | vscroll_indicator | yframe | flex,
            separator(),
            hbox({filler(), text("Enter/e edit  n new  Space on/off  d delete  ? help") | dim}),
        });
    });
    tab |= Modal(rule_form(s), &s->show_rule_form);
    tab |= Modal(rule_delete_dialog(s), &s->show_rule_delete);
    return tab;
}

// --- Reports tab ----------------------------------------------------------------------------

Component budget_dialog(const std::shared_ptr<State>& s) {
    auto save = [s] {
        if (s->reports.save_budget()) {
            s->show_budget = false;
        }
    };
    auto category = Dropdown(&s->reports.expense_categories(), &s->reports.budget_category_index);
    auto amount = Input(&s->reports.budget_amount, line_input("per month, e.g. 400", {}, save));
    auto buttons = Container::Horizontal({
        button("Save", save),
        button("Remove budget",
               [s] {
                   s->reports.remove_budget();
                   s->show_budget = false;
               }),
        button("Cancel", [s] { s->show_budget = false; }),
    });
    auto form = Container::Vertical({category, amount, buttons});
    return Renderer(form,
                    [s, category, amount, buttons] {
                        return dialog("Budget from " + s->reports.month_title(),
                                      vbox({
                                          labelled("Category", category->Render()),
                                          labelled("Per month", amount->Render()),
                                          separator(),
                                          buttons->Render(),
                                          status_line(s->reports.status),
                                      }));
                    }) |
           closes_on_escape(&s->show_budget);
}

/// A bar of `width` cells for value/max.
Element bar_element(std::int64_t value, std::int64_t max, int width, Color colour) {
    const float ratio =
        max <= 0 || value <= 0 ? 0.0F : static_cast<float>(value) / static_cast<float>(max);
    return gauge(std::min(ratio, 1.0F)) | color(colour) | size(WIDTH, EQUAL, width);
}

std::int64_t magnitude(core::Money m) {
    return m.is_negative() ? -m.cents() : m.cents();
}

Element reports_view(const State& state) {
    const auto& model = state.reports;
    const auto right = [](std::string value, int width) {
        return text(std::move(value)) | align_right | size(WIDTH, EQUAL, width);
    };
    const auto& maybe = model.overview();
    if (!maybe) {
        return text("No report available.") | dim;
    }
    const auto& o = *maybe;

    // Summary
    const auto summary_row = [&](const char* label, core::Money now, core::Money before) {
        return hbox({text(label) | size(WIDTH, EQUAL, 10), right(model.amount(now), 14),
                     right(model.amount(before), 14) | dim});
    };
    Elements summary = {
        hbox({text("") | size(WIDTH, EQUAL, 10), right("this month", 14),
              right("month before", 14) | dim}),
        summary_row("Income", o.summary.income, o.previous.income) | color(Color::Green),
        summary_row("Spending", o.summary.expenses, o.previous.expenses),
        summary_row("Net", o.summary.net(), o.previous.net()) | bold,
    };
    if (o.uncategorized > 0) {
        summary.push_back(text(std::to_string(o.uncategorized) + " uncategorised transaction(s)") |
                          color(Color::Yellow));
    }

    // Spending by category
    Elements spending = {text("Spending by category") | bold};
    std::int64_t max = 0;
    for (const auto& c : o.expenses) {
        max = std::max(max, magnitude(c.total));
    }
    for (std::size_t i = 0; i < o.expenses.size() && i < 10; ++i) {
        const auto& c = o.expenses[i];
        spending.push_back(hbox({text(core::utf8_truncate(c.name, 18)) | size(WIDTH, EQUAL, 19),
                                 right(model.amount(c.total), 12), text(" "),
                                 bar_element(magnitude(c.total), max, 24, Color::Red),
                                 right(std::to_string(c.share) + " %", 6) | dim}));
    }
    if (o.expenses.empty()) {
        spending.push_back(text("No spending this month.") | dim);
    }

    // Budgets
    Elements budgets = {text("Budgets") | bold};
    for (const auto& b : o.budgets) {
        const Color colour = b.level == app::BudgetLevel::Exceeded  ? Color::Red
                             : b.level == app::BudgetLevel::Warning ? Color::Yellow
                                                                    : Color::Green;
        budgets.push_back(hbox({text(core::utf8_truncate(b.category, 16)) | size(WIDTH, EQUAL, 17),
                                bar_element(b.spent.cents(), b.budget.cents(), 16, colour),
                                right(std::to_string(b.percent) + " %", 6) | color(colour),
                                right(model.amount(b.remaining()) + " left", 16) | dim}));
    }
    if (o.budgets.empty()) {
        budgets.push_back(text("No budgets. Press b to set one.") | dim);
    }

    // Trend
    std::int64_t trend_max = 0;
    for (const auto& m : model.trend()) {
        trend_max =
            std::max({trend_max, magnitude(m.summary.income), magnitude(m.summary.expenses)});
    }
    Elements trend = {text("12 months") | bold};
    for (const auto& m : model.trend()) {
        auto label = text(app::format_month(m.month));
        if (m.month == o.month) {
            label = label | inverted | bold;
        }
        trend.push_back(hbox({label, text("  "),
                              bar_element(magnitude(m.summary.income), trend_max, 20, Color::Green),
                              right(model.amount(m.summary.income), 12), text("  "),
                              bar_element(magnitude(m.summary.expenses), trend_max, 20, Color::Red),
                              right(model.amount(m.summary.expenses), 12),
                              right(model.amount(m.summary.net()), 12) | bold}));
    }

    return vbox({
        hbox({text(" < ") | dim, text(model.month_title()) | bold, text(" > ") | dim,
              text("  (" + o.currency + ")") | dim, filler(),
              text("Left/Right month  b budget  ? help") | dim}),
        separator(),
        hbox({vbox(std::move(summary)), text("   "), vbox(std::move(budgets)) | flex}),
        separator(),
        vbox(std::move(spending)),
        separator(),
        vbox(std::move(trend)),
        filler(),
    });
}

Component reports_tab(const std::shared_ptr<State>& s) {
    auto view = Renderer([s](bool /*focused*/) { return reports_view(*s); });
    view |= CatchEvent([s](const Event& event) {
        if (event == Event::ArrowLeft || event == Event::Character('[')) {
            s->reports.previous_month();
            return true;
        }
        if (event == Event::ArrowRight || event == Event::Character(']')) {
            s->reports.next_month();
            return true;
        }
        if (event == Event::Character('b')) {
            s->reports.start_budget();
            s->show_budget = true;
            return true;
        }
        if (event == Event::Character('r')) {
            s->reports.reload();
            return true;
        }
        return s->global_key(event);
    });
    view |= Modal(budget_dialog(s), &s->show_budget);
    return view;
}

// --- Recurring tab --------------------------------------------------------------------------

Component recurring_form(const std::shared_ptr<State>& s) {
    auto& r = s->recurring;
    auto save = [s] {
        if (s->recurring.save()) {
            s->show_recurring_form = false;
        }
    };
    auto name = Input(&r.name, line_input("e.g. Miete, Spotify", {}, save));
    auto amount = Input(&r.amount, line_input("negative for payments, e.g. -9,99", {}, save));
    auto frequency = Toggle(&RecurringModel::frequency_choices(), &r.frequency_index);
    auto start = Input(&r.start, line_input("first due date YYYY-MM-DD", {}, save));
    auto payee = Input(&r.payee, line_input("text in the bank's payee (default: name)", {}, save));
    auto tolerance = Input(&r.tolerance, line_input("allowed difference, e.g. 1,00", {}, save));
    auto category = Dropdown(&r.category_choices(), &r.category_index);
    auto auto_create = Checkbox("book automatically when due", &r.auto_create);
    auto buttons = Container::Horizontal({
        button("Save", save),
        button("Cancel", [s] { s->show_recurring_form = false; }),
    });
    auto form = Container::Vertical(
        {name, amount, frequency, start, payee, tolerance, category, auto_create, buttons});
    return Renderer(form,
                    [s, name, amount, frequency, start, payee, tolerance, category, auto_create,
                     buttons] {
                        return dialog(s->recurring.editing() ? "Edit recurring payment"
                                                             : "New recurring payment",
                                      vbox({
                                          labelled("Name", name->Render()),
                                          labelled("Amount", amount->Render()),
                                          labelled("Every", frequency->Render()),
                                          labelled("Starts", start->Render()),
                                          labelled("Payee", payee->Render()),
                                          labelled("Tolerance", tolerance->Render()),
                                          labelled("Category", category->Render()),
                                          labelled("", auto_create->Render()),
                                          separator(),
                                          hbox({buttons->Render(), filler(),
                                                text("Enter save  Esc cancel") | dim}),
                                          status_line(s->recurring.status),
                                      }));
                    }) |
           closes_on_escape(&s->show_recurring_form);
}

Component recurring_delete_dialog(const std::shared_ptr<State>& s) {
    auto buttons = Container::Horizontal({
        button("Delete",
               [s] {
                   s->show_recurring_delete = false;
                   s->recurring.remove_selected();
               }),
        button("Keep", [s] { s->show_recurring_delete = false; }),
    });
    return Renderer(buttons,
                    [s, buttons] {
                        return dialog("Delete recurring payment?",
                                      vbox({text("Its bookings stay; they are only unlinked."),
                                            separator(), buttons->Render()}));
                    }) |
           closes_on_escape(&s->show_recurring_delete);
}

Component recurring_tab(const std::shared_ptr<State>& s) {
    auto edit = [s] {
        if (s->recurring.selected_is_suggestion()) {
            s->recurring.accept_selected();
        } else if (s->recurring.start_edit()) {
            s->show_recurring_form = true;
        }
    };
    auto list = list_view(
        &s->recurring.lines(), &s->recurring.selected,
        [s](int index, bool selected, bool focused) {
            const auto i = static_cast<std::size_t>(index);
            auto element = text(s->recurring.lines()[i]);
            if (i >= s->recurring.payment_count()) {
                element |= color(Color::Cyan);
            } else if (s->recurring.lines()[i].find("paused") != std::string::npos) {
                element |= dim;
            }
            return highlight(element, selected, focused);
        },
        edit);
    list |= CatchEvent([s, edit](const Event& event) {
        if (event == Event::Character('n')) {
            s->recurring.start_new();
            s->show_recurring_form = true;
            return true;
        }
        if (event == Event::Character('e')) {
            edit();
            return true;
        }
        if (event == Event::Character('a')) {
            s->recurring.accept_selected();
            return true;
        }
        if (event == Event::Character('d') || event == Event::Delete) {
            if (!s->recurring.selected_is_suggestion() && s->recurring.payment_count() > 0) {
                s->show_recurring_delete = true;
            }
            return true;
        }
        if (event == Event::Character(' ')) {
            s->recurring.toggle_selected();
            return true;
        }
        if (event == Event::Character('r')) {
            s->recurring.reload();
            return true;
        }
        return s->global_key(event);
    });

    auto tab = Renderer(list, [s, list] {
        Elements upcoming;
        for (const auto& line : s->recurring.upcoming_lines()) {
            upcoming.push_back(text(line));
        }
        if (upcoming.empty()) {
            upcoming.push_back(text("Nothing due.") | dim);
        }
        return vbox({
            text(s->recurring.summary()) | dim,
            separator(),
            text("ID   Name                          Amount  Every     Next due    Category"
                 "          Booked") |
                dim,
            s->recurring.lines().empty()
                ? text("No recurring payments. Press n to add one; import bank exports to get "
                       "suggestions.") |
                      dim | flex
                : list->Render() | vscroll_indicator | yframe | flex,
            separator(),
            text("Next 30 days") | bold,
            vbox(std::move(upcoming)) | size(HEIGHT, LESS_THAN, 10),
            separator(),
            hbox({filler(),
                  text("Enter/e edit  a add suggestion  n new  Space pause  d delete  ? help") |
                      dim}),
        });
    });
    tab |= Modal(recurring_form(s), &s->show_recurring_form);
    tab |= Modal(recurring_delete_dialog(s), &s->show_recurring_delete);
    return tab;
}

// --- Help and frame -------------------------------------------------------------------------

Component help_dialog(const std::shared_ptr<State>& s) {
    auto close = Container::Horizontal({button("Close", [s] { s->show_help = false; })});
    return Renderer(close,
                    [close] {
                        return dialog(
                            "Keys",
                            vbox({
                                text("1-5 / F1-F5        switch tab"),
                                text("Left/Right or [ ]  previous/next month (reports)"),
                                text("b                  set a budget (reports)"),
                                text("a                  add a suggested payment (recurring)"),
                                text("Space              pause/resume (recurring), on/off (rules)"),
                                text("Arrows, PgUp/PgDn  move;  Tab  next field"),
                                text("Enter / e          edit the selected entry"),
                                text("n                  new transaction / rule"),
                                text("c                  assign a category by hand"),
                                text("a                  let rules decide the category again"),
                                text("u                  show only uncategorised"),
                                text("d / Del            delete (asks first)"),
                                text("/                  search"),
                                text("Space              enable/disable a rule"),
                                text("Esc                close a dialog;  q  quit"),
                                separator(),
                                close->Render(),
                            }));
                    }) |
           closes_on_escape(&s->show_help);
}

} // namespace

Component make_app(storage::Database& db, std::function<void()> quit) {
    auto s = std::make_shared<State>(db, std::move(quit));
    s->tx.reload();

    auto tabs = Container::Tab(
        {transactions_tab(s), import_tab(s), rules_tab(s), reports_tab(s), recurring_tab(s)},
        &s->tab);
    tabs |= CatchEvent([s](const Event& event) {
        const Event keys[] = {Event::F1, Event::F2, Event::F3, Event::F4, Event::F5};
        for (int i = 0; i < 5; ++i) {
            if (event == keys[i]) {
                s->switch_tab(i);
                return true;
            }
        }
        return false;
    });

    auto root = Renderer(tabs, [s, tabs] {
        const char* titles[] = {" 1 Transactions ", " 2 Import ", " 3 Rules ", " 4 Reports ",
                                " 5 Recurring "};
        Elements header = {text(" finance " + std::string(core::version()) + " ") | bold,
                           separator()};
        for (int i = 0; i < 5; ++i) {
            header.push_back(i == s->tab ? text(titles[i]) | inverted : text(titles[i]));
        }
        header.push_back(filler());
        header.push_back(text("? help  q quit ") | dim);
        return vbox({
            hbox(std::move(header)),
            separator(),
            tabs->Render() | flex,
            separator(),
            status_line(s->current_status()),
        });
    });
    root |= Modal(help_dialog(s), &s->show_help);
    return root;
}

int run(storage::Database& db) {
    // Book due auto-create payments first, so the lists show them.
    RecurringModel(db).run_due();
    auto app = App::Fullscreen();
    auto ui = make_app(db, app.ExitLoopClosure());
    app.Loop(ui);
    return 0;
}

} // namespace finance::tui
