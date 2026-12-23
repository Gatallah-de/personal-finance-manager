#pragma once

// View-models of the terminal UI: all screen state and logic, without FTXUI, so it can be
// tested directly. The FTXUI components in app.cpp only bind widgets to these fields and
// call their methods. Errors from the services are caught and turned into `status`.

#include <finance/app/importer.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/recurring.hpp>
#include <finance/app/reports.hpp>
#include <finance/app/rules.hpp>
#include <finance/core/money.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace finance::tui {

/// A message for the status line.
struct Status {
    std::string text;
    bool error = false;

    void ok(std::string message) { text = std::move(message), error = false; }
    void fail(std::string message) { text = std::move(message), error = true; }
};

/// Display form of a transaction, prepared once per reload.
struct TransactionRow {
    core::Id id = 0;
    std::string date;
    std::string account;
    std::string amount;
    bool negative = false;
    std::string payee; // display name
    std::string purpose;
    std::string category;      // empty when uncategorised
    std::string category_hint; // "manual", "rule #3", "bank", "transfer"
};

// --- Transactions -------------------------------------------------------------------------

class TransactionListModel {
public:
    explicit TransactionListModel(storage::Database& db);

    // Filters, bound to widgets. Call reload() after changing them.
    std::string search;
    int account_index = 0;  // into account_choices(); 0 = all accounts
    int category_index = 0; // into category_filter_choices(); 0 = all, 1 = uncategorised
    std::string month;      // "YYYY-MM"; empty = all dates

    void reload();
    [[nodiscard]] const std::vector<TransactionRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] const std::vector<std::string>& lines() const noexcept { return lines_; }
    int selected = 0; // index into rows(), bound to the list
    [[nodiscard]] std::optional<core::Id> selected_id() const;
    [[nodiscard]] std::string summary() const; // "12 transactions, total -71.65 EUR"

    [[nodiscard]] const std::vector<std::string>& account_choices() const noexcept {
        return account_choices_;
    }
    [[nodiscard]] const std::vector<std::string>& category_filter_choices() const noexcept {
        return category_filter_choices_;
    }
    /// Category names for the quick-assign picker.
    [[nodiscard]] const std::vector<std::string>& categories() const noexcept {
        return categories_;
    }

    // Actions on the selected transaction. Return false (and set status) on failure.
    bool assign_category(const std::string& name); // manual category
    bool automatic_category();                     // hand back to rules / bank category
    bool remove_selected();

    Status status;

private:
    void load_choices();

    storage::Database& db_;
    app::Ledger ledger_;
    std::vector<TransactionRow> rows_;
    std::vector<std::string> lines_; // pre-formatted list lines
    std::vector<std::string> account_choices_;
    std::vector<std::string> category_filter_choices_;
    std::vector<std::string> categories_;
    std::string summary_;
    core::NumberFormat numbers_ = core::kGermanNumbers;
};

/// The add/edit dialog.
class TransactionForm {
public:
    explicit TransactionForm(storage::Database& db);

    void start_new();
    /// Returns false (status set) if the transaction does not exist.
    bool start_edit(core::Id id);
    [[nodiscard]] bool editing() const noexcept { return editing_.has_value(); }

    // Fields, bound to widgets.
    std::string date; // YYYY-MM-DD
    std::string amount;
    std::string payee;
    std::string purpose;
    std::string notes;
    int account_index = 0;
    int category_index = 0; // into category_choices(); 0 = automatic

    [[nodiscard]] const std::vector<std::string>& account_choices() const noexcept {
        return accounts_;
    }
    [[nodiscard]] const std::vector<std::string>& category_choices() const noexcept {
        return categories_;
    }

    /// Validates and saves. On success returns the id; on failure sets status.
    std::optional<core::Id> save();
    Status status;

private:
    void load_choices();

    storage::Database& db_;
    app::Ledger ledger_;
    std::optional<core::Id> editing_;
    core::NumberFormat numbers_ = core::kGermanNumbers;
    std::vector<std::string> accounts_;
    std::vector<std::string> categories_;
};

// --- Import ---------------------------------------------------------------------------------

class ImportWizard {
public:
    enum class Step { Choose, Preview, Done };

    explicit ImportWizard(storage::Database& db);

    // Step 1, bound to widgets.
    std::string path;
    int profile_index = 0; // into profile_choices(); 0 = detect
    int account_index = 0; // into account_choices(); 0 = automatic

    [[nodiscard]] const std::vector<std::string>& profile_choices() const noexcept {
        return profiles_;
    }
    [[nodiscard]] const std::vector<std::string>& account_choices() const noexcept {
        return accounts_;
    }

    /// Dry run of the chosen file -> Preview.
    bool preview();
    /// Imports for real -> Done.
    bool confirm();
    /// Back to Choose (keeps the path).
    void back();
    void reload_choices();

    [[nodiscard]] Step step() const noexcept { return step_; }
    /// The dry run (Preview) or the import (Done).
    [[nodiscard]] const std::optional<app::ImportReport>& report() const noexcept {
        return report_;
    }
    /// Summary lines of report() for display.
    [[nodiscard]] std::vector<std::string> report_lines() const;
    [[nodiscard]] core::NumberFormat numbers() const noexcept { return numbers_; }

    Status status;

private:
    app::ImportOptions options() const;

    storage::Database& db_;
    app::ImportService importer_;
    Step step_ = Step::Choose;
    std::optional<app::ImportReport> report_;
    std::vector<std::string> profiles_;
    std::vector<std::string> profile_names_; // parallel to profiles_ (without "detect")
    std::vector<std::string> accounts_;
    core::NumberFormat numbers_ = core::kGermanNumbers;
};

// --- Rules ----------------------------------------------------------------------------------

class RulesModel {
public:
    explicit RulesModel(storage::Database& db);

    void reload();
    [[nodiscard]] const std::vector<core::Rule>& rules() const noexcept { return rules_; }
    [[nodiscard]] const std::vector<std::string>& lines() const noexcept { return lines_; }
    int selected = 0;

    // The form, bound to widgets.
    std::string pattern;
    int category_index = 0;
    int field_index = 0; // any, payee, purpose
    int match_index = 0; // contains, equals, regex
    std::string min_amount;
    std::string max_amount;
    std::string priority = "100";

    void start_new();
    bool start_edit(); // the selected rule
    [[nodiscard]] bool editing() const noexcept { return editing_.has_value(); }

    /// Dry run of saving the form: how many transactions would change. Sets status.
    std::optional<std::size_t> preview();
    bool save();
    bool remove_selected();
    bool toggle_selected(); // enable/disable

    [[nodiscard]] const std::vector<std::string>& category_choices() const noexcept {
        return categories_;
    }
    static const std::vector<std::string>& field_choices();
    static const std::vector<std::string>& match_choices();

    Status status;

private:
    std::optional<app::RuleSpec> spec_from_form();
    std::optional<app::RuleChangeResult> submit(bool dry_run);

    storage::Database& db_;
    app::RuleService service_;
    app::Ledger ledger_;
    std::vector<core::Rule> rules_;
    std::vector<std::string> lines_;
    std::vector<std::string> categories_;
    std::optional<core::Id> editing_;
    core::NumberFormat numbers_ = core::kGermanNumbers;
};

// --- Reports --------------------------------------------------------------------------------

class ReportsModel {
public:
    explicit ReportsModel(storage::Database& db);

    void reload();
    void previous_month();
    void next_month();
    void set_month(app::Month month);
    [[nodiscard]] app::Month month() const noexcept { return month_; }
    [[nodiscard]] std::string month_title() const; // "December 2026"

    /// Empty if the report could not be built (status says why).
    [[nodiscard]] const std::optional<app::MonthOverview>& overview() const noexcept {
        return overview_;
    }
    [[nodiscard]] const std::vector<app::MonthTotals>& trend() const noexcept { return trend_; }
    [[nodiscard]] std::string amount(core::Money money) const;

    // Budget dialog, bound to widgets.
    int budget_category_index = 0;
    std::string budget_amount;
    void start_budget(); // preselects the largest spending category without a budget
    bool save_budget();  // from the shown month on
    bool remove_budget();
    [[nodiscard]] const std::vector<std::string>& expense_categories() const noexcept {
        return expense_categories_;
    }

    Status status;

private:
    storage::Database& db_;
    app::ReportService reports_;
    app::BudgetService budgets_;
    app::Month month_;
    std::optional<app::MonthOverview> overview_;
    std::vector<app::MonthTotals> trend_;
    std::vector<std::string> expense_categories_;
    core::NumberFormat numbers_ = core::kGermanNumbers;
};

// --- Recurring ------------------------------------------------------------------------------

/// Recurring payments followed by detected candidates ("suggestions") in one list.
class RecurringModel {
public:
    explicit RecurringModel(storage::Database& db);

    /// Links new bookings, then reloads payments, suggestions and the next 30 days.
    void reload();
    /// For tests: the date "today" is taken from (default: the real date).
    void set_today(core::Date today);

    [[nodiscard]] const std::vector<std::string>& lines() const noexcept { return lines_; }
    [[nodiscard]] const std::vector<std::string>& upcoming_lines() const noexcept {
        return upcoming_lines_;
    }
    [[nodiscard]] std::size_t payment_count() const noexcept { return payments_.size(); }
    [[nodiscard]] std::size_t suggestion_count() const noexcept { return candidates_.size(); }
    [[nodiscard]] bool selected_is_suggestion() const noexcept;
    [[nodiscard]] bool selected_is_paused() const noexcept;
    [[nodiscard]] std::string summary() const { return summary_; }
    int selected = 0;

    // The form, bound to widgets.
    std::string name;
    std::string amount;      // signed: negative for payments
    int frequency_index = 1; // weekly, monthly, quarterly, yearly
    std::string start;       // YYYY-MM-DD
    std::string payee;       // empty: the name
    std::string tolerance;
    int category_index = 0; // 0 = none
    bool auto_create = false;

    void start_new();
    bool start_edit(); // the selected payment
    [[nodiscard]] bool editing() const noexcept { return editing_.has_value(); }
    bool save();
    bool remove_selected();
    bool toggle_selected(); // pause / resume
    bool accept_selected(); // add the selected suggestion
    /// Books due auto-create payments up to today. Returns how many were booked.
    std::size_t run_due();

    [[nodiscard]] const std::vector<std::string>& category_choices() const noexcept {
        return categories_;
    }
    static const std::vector<std::string>& frequency_choices();

    Status status;

private:
    storage::Database& db_;
    app::RecurringService service_;
    app::Ledger ledger_;
    std::optional<core::Date> today_;
    std::vector<app::RecurringView> payments_;
    std::vector<core::Candidate> candidates_;
    std::vector<std::string> lines_;
    std::vector<std::string> upcoming_lines_;
    std::vector<std::string> categories_; // index 0: "(none)"
    std::string summary_;
    std::optional<core::Id> editing_;
    core::NumberFormat numbers_ = core::kGermanNumbers;

    [[nodiscard]] core::Date today() const;
};

} // namespace finance::tui
