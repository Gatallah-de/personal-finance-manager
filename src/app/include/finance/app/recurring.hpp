#pragma once

#include <finance/core/recurring.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/recurring_repository.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::app {

struct RecurringSpec {
    std::string name;
    std::string account;                  // empty: the only account
    std::string category;                 // empty: none
    core::Money amount;                   // signed
    std::optional<core::Money> tolerance; // default: 0, the exact amount
    std::string payee_pattern;            // empty: the name
    core::Frequency frequency = core::Frequency::Monthly;
    core::Date start{}; // the first occurrence
    bool auto_create = false;
};

struct RecurringPatch {
    std::optional<std::string> name;
    std::optional<std::string> category; // "" clears it
    std::optional<core::Money> amount;
    std::optional<core::Money> tolerance;
    std::optional<std::string> payee_pattern;
    std::optional<core::Frequency> frequency;
    std::optional<core::Date> start;    // moves the schedule (anchor and next due)
    std::optional<core::Date> next_due; // e.g. to skip an occurrence
    std::optional<bool> auto_create;
    std::optional<bool> active;
};

/// A recurring payment with display names and booking statistics.
struct RecurringView {
    core::Recurring recurring;
    std::string account;
    std::string category; // empty: none
    std::int64_t bookings = 0;
    std::optional<core::Date> last_booking;
    /// The monthly equivalent (weekly * 52 / 12, quarterly / 3, yearly / 12) for budgeting.
    [[nodiscard]] core::Money monthly() const;
};

struct UpcomingPayment {
    RecurringView payment;
    core::Date date{};
    bool overdue = false; // due more than the match window ago without a booking
};

struct SyncReport {
    std::int64_t linked = 0;   // bookings newly linked to a recurring payment
    std::int64_t replaced = 0; // auto-created entries replaced by the imported booking
};

struct CreatedPayment {
    std::string name;
    core::Date date{};
    core::Money amount;
    core::Id transaction_id = 0; // 0 in a dry run
};

/// Recurring payments: schedules, linking bookings to them, detection and auto-creation.
///
/// A booking belongs to a recurring payment when it is on the same account, its payee contains
/// the payee pattern and its amount is within the tolerance. Linking moves the next due date
/// past the occurrence the booking paid. Entries made by auto-create carry a note; when the
/// bank's booking for the same occurrence is imported later, it replaces the entry, so an
/// account that is imported as well never counts a payment twice.
class RecurringService {
public:
    explicit RecurringService(storage::Database& db);

    /// Adds and links the existing bookings that match.
    RecurringView add(const RecurringSpec& spec);
    RecurringView update(core::Id id, const RecurringPatch& patch);
    /// Deletes; the linked transactions stay.
    void remove(core::Id id);
    [[nodiscard]] RecurringView get(core::Id id);
    [[nodiscard]] std::vector<RecurringView> list();
    /// The bookings linked to a recurring payment, oldest first.
    [[nodiscard]] std::vector<storage::RecurringBooking> bookings(core::Id id);

    /// Links unlinked bookings to the active recurring payments they match.
    SyncReport sync();

    /// Series in the bookings that look recurring and are not covered by a recurring payment
    /// yet. Payees are shown cleaned (display_payee).
    [[nodiscard]] std::vector<core::Candidate> detect();
    /// Creates a recurring payment from a detected series and links its bookings.
    RecurringView accept(const core::Candidate& candidate);

    /// Occurrences due from today's overdue ones up to and including `until`.
    [[nodiscard]] std::vector<UpcomingPayment> upcoming(core::Date today, core::Date until);

    /// Books the due occurrences (next due <= until) of auto-create payments.
    std::vector<CreatedPayment> run(core::Date until, bool dry_run = false);

    /// The note that marks entries made by auto-create.
    static std::string auto_note(core::Id recurring_id);

private:
    RecurringView view(const core::Recurring& recurring);
    void link_and_advance(core::Recurring& recurring, SyncReport& report,
                          std::optional<std::vector<core::Id>> only = std::nullopt);

    storage::Database& db_;
};

} // namespace finance::app
