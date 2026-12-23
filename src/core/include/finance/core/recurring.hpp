#pragma once

#include <finance/core/date.hpp>
#include <finance/core/money.hpp>
#include <finance/core/types.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::core {

enum class Frequency { Weekly, Monthly, Quarterly, Yearly };

std::string_view to_string(Frequency frequency) noexcept;
std::optional<Frequency> parse_frequency(std::string_view text);

/// A payment that repeats: rent, salary, subscriptions.
struct Recurring {
    Id id = 0;
    std::string name;
    Id account_id = 0;
    std::optional<Id> category_id;
    Money amount;              // signed, as the transactions
    Money tolerance;           // a booking matches if its amount is within amount +- tolerance
    std::string payee_pattern; // matched (case-insensitive, contains) against the payee
    Frequency frequency = Frequency::Monthly;
    Date anchor{};   // the first occurrence; later ones keep its day (clamped to month end)
    Date next_due{}; // the next occurrence not booked yet
    bool auto_create = false;
    bool active = true;
};

/// The n-th occurrence after the anchor (n = 0: the anchor). A monthly payment anchored on the
/// 31st falls on the last day of shorter months, and returns to the 31st afterwards.
Date occurrence(Date anchor, Frequency frequency, int n);
/// The first occurrence strictly after `date` (the anchor if `date` is before it).
Date next_occurrence(Date anchor, Frequency frequency, Date date);
/// The occurrence closest to `date` (the earlier one on a tie).
Date nearest_occurrence(Date anchor, Frequency frequency, Date date);
/// How many days a booking may be away from its due date and still count for it.
int match_window_days(Frequency frequency) noexcept;
/// The usual distance between occurrences in days (7, 30, 91, 365).
int period_days(Frequency frequency) noexcept;

/// Whether a payee matches a recurring payment's pattern. Ignores case and repeated
/// spaces; an empty pattern matches nothing.
bool payee_matches(std::string_view pattern, std::string_view payee);
/// Whether a booking's amount fits a recurring payment (same sign, within the tolerance).
bool amount_matches(const Recurring& recurring, Money amount);

// --- Detection ----------------------------------------------------------------------------

struct DetectionInput {
    Id id = 0;
    Id account_id = 0;
    Date date{};
    Money amount;
    std::string payee; // shown name (already cleaned with display_payee)
    std::optional<Id> category_id;
};

struct Candidate {
    Id account_id = 0;
    std::string payee;
    Money amount;    // of the latest booking (prices change)
    Money tolerance; // covers the amounts seen
    Frequency frequency = Frequency::Monthly;
    Date first{};
    Date last{};
    Date next_due{};
    std::optional<Id> category_id; // the most frequent one
    std::vector<Id> transaction_ids;
};

struct DetectionOptions {
    std::size_t min_occurrences = 3; // 2 suffice for yearly payments
    /// The amounts may differ by this share of the typical amount (or 1.00, if more).
    int amount_variation_percent = 15;
};

/// Finds series of bookings with the same account, payee and sign that repeat weekly,
/// monthly, quarterly or yearly with stable amounts. Series whose last booking is long
/// overdue relative to `as_of` (cancelled subscriptions) are left out. Sorted by account,
/// then by largest amount.
std::vector<Candidate> detect_recurring(std::vector<DetectionInput> bookings, Date as_of,
                                        const DetectionOptions& options = {});

} // namespace finance::core
