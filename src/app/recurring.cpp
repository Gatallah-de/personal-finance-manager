#include <finance/app/errors.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/recurring.hpp>
#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>
#include <finance/storage/recurring_repository.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <algorithm>
#include <chrono>
#include <set>

namespace finance::app {

using namespace std::chrono;

namespace {

bool before(core::Date a, core::Date b) {
    return sys_days{a} < sys_days{b};
}

core::Date add_days(core::Date date, int count) {
    return core::Date{sys_days{date} + std::chrono::days{count}};
}

int distance_days(core::Date a, core::Date b) {
    const auto d = (sys_days{a} - sys_days{b}).count();
    return static_cast<int>(d < 0 ? -d : d);
}

core::Account resolve_account(storage::Database& db, std::string_view name) {
    storage::AccountRepository accounts(db);
    if (!core::trim(name).empty()) {
        if (auto found = accounts.find_by_name(core::trim(name))) {
            return *found;
        }
        throw UserError("no account named '" + std::string(core::trim(name)) + "'");
    }
    auto all = accounts.list();
    if (all.size() == 1) {
        return all.front();
    }
    if (all.empty()) {
        throw UserError("there are no accounts yet; create one first");
    }
    throw UserError("there are " + std::to_string(all.size()) +
                    " accounts; specify which one to use");
}

std::optional<core::Id> resolve_category(storage::Database& db, std::string_view name) {
    if (core::trim(name).empty()) {
        return std::nullopt;
    }
    if (auto found = storage::CategoryRepository(db).find_by_name(core::trim(name))) {
        return found->id;
    }
    throw UserError("no category named '" + std::string(core::trim(name)) + "'");
}

void validate(const core::Recurring& r) {
    if (core::trim(r.name).empty()) {
        throw UserError("a recurring payment needs a name");
    }
    if (r.amount.is_zero()) {
        throw UserError("the amount must not be zero (negative for payments, positive for income)");
    }
    if (r.tolerance.is_negative()) {
        throw UserError("the tolerance must not be negative");
    }
    if (!r.anchor.ok() || !r.next_due.ok()) {
        throw UserError("invalid date");
    }
}

/// Matches a booking's payee as stored and as shown (e.g. "PayPal" for PayPal's legal name).
bool booking_matches(const core::Recurring& r, const storage::RecurringBooking& b) {
    return (core::payee_matches(r.payee_pattern, b.payee) ||
            core::payee_matches(r.payee_pattern, core::display_payee(b.payee))) &&
           core::amount_matches(r, b.amount);
}

} // namespace

core::Money RecurringView::monthly() const {
    const auto cents = recurring.amount.cents();
    switch (recurring.frequency) {
    case core::Frequency::Weekly:
        return core::Money::from_cents(cents * 52 / 12);
    case core::Frequency::Monthly:
        return recurring.amount;
    case core::Frequency::Quarterly:
        return core::Money::from_cents(cents / 3);
    case core::Frequency::Yearly:
        return core::Money::from_cents(cents / 12);
    }
    return recurring.amount;
}

RecurringService::RecurringService(storage::Database& db) : db_(db) {}

std::string RecurringService::auto_note(core::Id recurring_id) {
    return "auto-created (recurring #" + std::to_string(recurring_id) + ")";
}

RecurringView RecurringService::view(const core::Recurring& recurring) {
    RecurringView v;
    v.recurring = recurring;
    if (const auto account = storage::AccountRepository(db_).find(recurring.account_id)) {
        v.account = account->name;
    }
    if (recurring.category_id) {
        if (const auto category = storage::CategoryRepository(db_).find(*recurring.category_id)) {
            v.category = category->name;
        }
    }
    const auto stats = storage::RecurringRepository(db_).stats();
    if (const auto it = stats.find(recurring.id); it != stats.end()) {
        v.bookings = it->second.count;
        v.last_booking = it->second.last;
    }
    return v;
}

void RecurringService::link_and_advance(core::Recurring& r, SyncReport& report,
                                        std::optional<std::vector<core::Id>> only) {
    storage::RecurringRepository repository(db_);
    storage::TransactionRepository transactions(db_);
    const int window = core::match_window_days(r.frequency);
    const core::Date earliest = add_days(r.anchor, -window);

    std::set<core::Id> removed;
    for (const auto& b : repository.bookings(r.account_id, true)) {
        const bool wanted = only ? std::find(only->begin(), only->end(), b.id) != only->end()
                                 : !before(b.date, earliest) && booking_matches(r, b);
        if (!wanted) {
            continue;
        }
        repository.link(b.id, r.id);
        ++report.linked;
        if (!b.imported || !r.auto_create) {
            continue;
        }
        // The bank's booking replaces the entry auto-create made for the same occurrence.
        for (const auto& placeholder : repository.linked(r.id)) {
            if (!placeholder.imported && placeholder.notes == auto_note(r.id) &&
                !removed.contains(placeholder.id) &&
                distance_days(placeholder.date, b.date) <= window &&
                core::amount_matches(r, placeholder.amount)) {
                transactions.remove(placeholder.id);
                removed.insert(placeholder.id);
                ++report.replaced;
                break;
            }
        }
    }

    // The next due date follows the occurrence the latest booking paid.
    const auto linked = repository.linked(r.id);
    if (!linked.empty()) {
        const auto paid = core::nearest_occurrence(r.anchor, r.frequency, linked.back().date);
        const auto due = core::next_occurrence(r.anchor, r.frequency, paid);
        if (before(r.next_due, due)) {
            r.next_due = due;
            repository.set_next_due(r.id, due);
        }
    }
}

RecurringView RecurringService::add(const RecurringSpec& spec) {
    core::Recurring r;
    r.name = core::normalize_spaces(spec.name);
    r.account_id = resolve_account(db_, spec.account).id;
    r.category_id = resolve_category(db_, spec.category);
    r.amount = spec.amount;
    r.tolerance = spec.tolerance.value_or(core::Money{});
    r.payee_pattern =
        core::normalize_spaces(spec.payee_pattern.empty() ? spec.name : spec.payee_pattern);
    r.frequency = spec.frequency;
    r.anchor = spec.start;
    r.next_due = spec.start;
    r.auto_create = spec.auto_create;
    validate(r);

    storage::TransactionGuard guard(db_);
    r.id = storage::RecurringRepository(db_).insert(r);
    SyncReport report;
    link_and_advance(r, report);
    guard.commit();
    return view(r);
}

RecurringView RecurringService::update(core::Id id, const RecurringPatch& patch) {
    storage::RecurringRepository repository(db_);
    auto found = repository.find(id);
    if (!found) {
        throw UserError("no recurring payment #" + std::to_string(id));
    }
    core::Recurring r = *found;
    if (patch.name) {
        r.name = core::normalize_spaces(*patch.name);
    }
    if (patch.category) {
        r.category_id = resolve_category(db_, *patch.category);
    }
    if (patch.amount) {
        r.amount = *patch.amount;
    }
    if (patch.tolerance) {
        r.tolerance = *patch.tolerance;
    }
    if (patch.payee_pattern) {
        r.payee_pattern = core::normalize_spaces(*patch.payee_pattern);
    }
    if (patch.frequency) {
        r.frequency = *patch.frequency;
    }
    const bool rescheduled = patch.start || patch.frequency;
    if (patch.start) {
        r.anchor = *patch.start;
    }
    if (rescheduled) {
        r.next_due = r.anchor;
    }
    if (patch.next_due) {
        r.next_due = *patch.next_due;
    }
    if (patch.auto_create) {
        r.auto_create = *patch.auto_create;
    }
    if (patch.active) {
        r.active = *patch.active;
    }
    validate(r);

    storage::TransactionGuard guard(db_);
    repository.update(r);
    if (r.active && !patch.next_due) {
        SyncReport report;
        link_and_advance(r, report);
    }
    guard.commit();
    return view(r);
}

void RecurringService::remove(core::Id id) {
    storage::RecurringRepository repository(db_);
    if (!repository.find(id)) {
        throw UserError("no recurring payment #" + std::to_string(id));
    }
    repository.remove(id);
}

RecurringView RecurringService::get(core::Id id) {
    const auto found = storage::RecurringRepository(db_).find(id);
    if (!found) {
        throw UserError("no recurring payment #" + std::to_string(id));
    }
    return view(*found);
}

std::vector<RecurringView> RecurringService::list() {
    std::vector<RecurringView> result;
    for (const auto& r : storage::RecurringRepository(db_).list()) {
        result.push_back(view(r));
    }
    return result;
}

std::vector<storage::RecurringBooking> RecurringService::bookings(core::Id id) {
    (void)get(id); // throws for unknown ids
    return storage::RecurringRepository(db_).linked(id);
}

SyncReport RecurringService::sync() {
    SyncReport report;
    storage::TransactionGuard guard(db_);
    for (auto& r : storage::RecurringRepository(db_).list()) {
        if (r.active) {
            link_and_advance(r, report);
        }
    }
    guard.commit();
    return report;
}

std::vector<core::Candidate> RecurringService::detect() {
    storage::RecurringRepository repository(db_);
    const auto all = repository.bookings(std::nullopt, false);
    if (all.empty()) {
        return {};
    }
    // Judge "still running" against the latest booking, so older exports work as well.
    core::Date as_of = all.front().date;
    std::vector<core::DetectionInput> inputs;
    for (const auto& b : all) {
        if (before(as_of, b.date)) {
            as_of = b.date;
        }
        if (!b.recurring_id) {
            inputs.push_back({b.id, b.account_id, b.date, b.amount, core::display_payee(b.payee),
                              b.category_id});
        }
    }
    const auto existing = repository.list();
    std::vector<core::Candidate> result;
    for (auto& c : core::detect_recurring(std::move(inputs), as_of)) {
        // Payments that already have a recurring entry (active or paused) are not suggested.
        const bool covered = std::any_of(existing.begin(), existing.end(), [&](const auto& r) {
            return r.account_id == c.account_id &&
                   r.amount.is_negative() == c.amount.is_negative() &&
                   core::payee_matches(r.payee_pattern, c.payee);
        });
        if (!covered) {
            result.push_back(std::move(c));
        }
    }
    return result;
}

RecurringView RecurringService::accept(const core::Candidate& candidate) {
    core::Recurring r;
    r.name = candidate.payee;
    r.account_id = candidate.account_id;
    r.category_id = candidate.category_id;
    r.amount = candidate.amount;
    r.tolerance = candidate.tolerance;
    r.payee_pattern = candidate.payee;
    r.frequency = candidate.frequency;
    r.anchor = candidate.last;
    r.next_due = candidate.next_due;
    validate(r);

    storage::TransactionGuard guard(db_);
    r.id = storage::RecurringRepository(db_).insert(r);
    SyncReport report;
    link_and_advance(r, report, candidate.transaction_ids);
    guard.commit();
    return view(r);
}

std::vector<UpcomingPayment> RecurringService::upcoming(core::Date today, core::Date until) {
    std::vector<UpcomingPayment> result;
    for (const auto& v : list()) {
        const auto& r = v.recurring;
        if (!r.active) {
            continue;
        }
        const int window = core::match_window_days(r.frequency);
        core::Date date = r.next_due;
        if (before(add_days(date, window), today)) {
            // Missed: shown once, then the schedule continues from today.
            result.push_back({v, date, true});
            while (before(add_days(date, window), today)) {
                date = core::next_occurrence(r.anchor, r.frequency, date);
            }
        }
        for (int guard = 0; !before(until, date) && guard < 1000; ++guard) {
            result.push_back({v, date, false});
            date = core::next_occurrence(r.anchor, r.frequency, date);
        }
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const auto& a, const auto& b) { return before(a.date, b.date); });
    return result;
}

std::vector<CreatedPayment> RecurringService::run(core::Date until, bool dry_run) {
    std::vector<CreatedPayment> created;
    storage::RecurringRepository repository(db_);
    Ledger ledger(db_);
    storage::TransactionGuard guard(db_);
    for (auto r : repository.list()) {
        if (!r.active || !r.auto_create) {
            continue;
        }
        const auto v = view(r);
        for (int n = 0; !before(until, r.next_due) && n < 1000; ++n) {
            NewTransaction t;
            t.account = v.account;
            t.date = r.next_due;
            t.amount = r.amount;
            t.payee = r.name;
            t.category = v.category;
            t.notes = auto_note(r.id);
            const auto transaction = ledger.add_transaction(t);
            repository.link(transaction.id, r.id);
            created.push_back({r.name, r.next_due, r.amount, dry_run ? 0 : transaction.id});
            r.next_due = core::next_occurrence(r.anchor, r.frequency, r.next_due);
            repository.set_next_due(r.id, r.next_due);
        }
    }
    if (!dry_run) {
        guard.commit();
    }
    return created;
}

} // namespace finance::app
