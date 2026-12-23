#include <finance/core/recurring.hpp>
#include <finance/core/text.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <tuple>

namespace finance::core {

using namespace std::chrono;

namespace {

int days_between(Date from, Date to) {
    return static_cast<int>((sys_days{to} - sys_days{from}).count());
}

Date add_days(Date date, int count) {
    return Date{sys_days{date} + std::chrono::days{count}};
}

Date add_months_clamped(Date anchor, int count) {
    const year_month ym = year_month{anchor.year(), anchor.month()} + std::chrono::months{count};
    const auto month_end = year_month_day_last{ym.year(), month_day_last{ym.month()}}.day();
    return Date{ym.year(), ym.month(), std::min(anchor.day(), month_end)};
}

struct Range {
    int min_days;
    int max_days;
};

/// Intervals between bookings that count as the frequency (bank holidays and weekends shift
/// bookings by a few days).
Range interval_range(Frequency frequency) {
    switch (frequency) {
    case Frequency::Weekly:
        return {5, 9};
    case Frequency::Monthly:
        return {25, 36};
    case Frequency::Quarterly:
        return {80, 100};
    case Frequency::Yearly:
        return {345, 385};
    }
    return {0, 0};
}

std::int64_t magnitude(Money m) {
    return m.is_negative() ? -m.cents() : m.cents();
}

template <typename T>
T median(std::vector<T> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

std::string key_of(std::string_view payee) {
    return fold_case(normalize_spaces(payee));
}

} // namespace

std::string_view to_string(Frequency frequency) noexcept {
    switch (frequency) {
    case Frequency::Weekly:
        return "weekly";
    case Frequency::Monthly:
        return "monthly";
    case Frequency::Quarterly:
        return "quarterly";
    case Frequency::Yearly:
        return "yearly";
    }
    return "monthly";
}

std::optional<Frequency> parse_frequency(std::string_view text) {
    const std::string value = to_lower_ascii(trim(text));
    for (const auto f :
         {Frequency::Weekly, Frequency::Monthly, Frequency::Quarterly, Frequency::Yearly}) {
        if (value == to_string(f)) {
            return f;
        }
    }
    return std::nullopt;
}

Date occurrence(Date anchor, Frequency frequency, int n) {
    switch (frequency) {
    case Frequency::Weekly:
        return add_days(anchor, 7 * n);
    case Frequency::Monthly:
        return add_months_clamped(anchor, n);
    case Frequency::Quarterly:
        return add_months_clamped(anchor, 3 * n);
    case Frequency::Yearly:
        return add_months_clamped(anchor, 12 * n);
    }
    return anchor;
}

Date next_occurrence(Date anchor, Frequency frequency, Date date) {
    if (sys_days{date} < sys_days{anchor}) {
        return anchor;
    }
    // Estimate from the average period, then correct.
    int n = std::max(0, days_between(anchor, date) / period_days(frequency) - 1);
    while (sys_days{occurrence(anchor, frequency, n)} <= sys_days{date}) {
        ++n;
    }
    while (n > 0 && sys_days{occurrence(anchor, frequency, n - 1)} > sys_days{date}) {
        --n;
    }
    return occurrence(anchor, frequency, n);
}

Date nearest_occurrence(Date anchor, Frequency frequency, Date date) {
    const Date after = next_occurrence(anchor, frequency, date);
    if (sys_days{date} < sys_days{anchor}) {
        return anchor;
    }
    // The occurrence on or before the date.
    Date before = anchor;
    for (int n = std::max(0, days_between(anchor, date) / period_days(frequency) + 1); n >= 0;
         --n) {
        const Date candidate = occurrence(anchor, frequency, n);
        if (sys_days{candidate} <= sys_days{date}) {
            before = candidate;
            break;
        }
    }
    return days_between(before, date) <= days_between(date, after) ? before : after;
}

int match_window_days(Frequency frequency) noexcept {
    switch (frequency) {
    case Frequency::Weekly:
        return 3;
    case Frequency::Monthly:
        return 7;
    case Frequency::Quarterly:
        return 10;
    case Frequency::Yearly:
        return 14;
    }
    return 7;
}

int period_days(Frequency frequency) noexcept {
    switch (frequency) {
    case Frequency::Weekly:
        return 7;
    case Frequency::Monthly:
        return 30;
    case Frequency::Quarterly:
        return 91;
    case Frequency::Yearly:
        return 365;
    }
    return 30;
}

bool payee_matches(std::string_view pattern, std::string_view payee) {
    const std::string needle = key_of(pattern);
    if (needle.empty()) {
        return false;
    }
    return key_of(payee).find(needle) != std::string::npos;
}

bool amount_matches(const Recurring& recurring, Money amount) {
    if (amount.is_negative() != recurring.amount.is_negative() || amount.is_zero()) {
        return false;
    }
    const std::int64_t difference = amount.cents() - recurring.amount.cents();
    return (difference < 0 ? -difference : difference) <= recurring.tolerance.cents();
}

std::vector<Candidate> detect_recurring(std::vector<DetectionInput> bookings, Date as_of,
                                        const DetectionOptions& options) {
    // Group by account, payee and sign.
    std::map<std::tuple<Id, std::string, bool>, std::vector<DetectionInput>> groups;
    for (auto& b : bookings) {
        if (b.amount.is_zero() || key_of(b.payee).empty()) {
            continue;
        }
        groups[{b.account_id, key_of(b.payee), b.amount.is_negative()}].push_back(std::move(b));
    }

    std::vector<Candidate> result;
    for (auto& [key, list] : groups) {
        if (list.size() < 2) {
            continue;
        }
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
            return std::tie(a.date, a.id) < std::tie(b.date, b.id);
        });

        std::vector<int> intervals;
        for (std::size_t i = 1; i < list.size(); ++i) {
            intervals.push_back(days_between(list[i - 1].date, list[i].date));
        }
        const int typical_interval = median(intervals);

        std::optional<Frequency> frequency;
        for (const auto f :
             {Frequency::Weekly, Frequency::Monthly, Frequency::Quarterly, Frequency::Yearly}) {
            const auto range = interval_range(f);
            if (typical_interval >= range.min_days && typical_interval <= range.max_days) {
                frequency = f;
            }
        }
        if (!frequency) {
            continue;
        }
        const std::size_t needed = *frequency == Frequency::Yearly ? 2 : options.min_occurrences;
        if (list.size() < needed) {
            continue;
        }
        // At least three quarters of the intervals must fit (one late or skipped booking is fine).
        const auto range = interval_range(*frequency);
        const auto fitting = std::count_if(intervals.begin(), intervals.end(), [&](int d) {
            return d >= range.min_days && d <= range.max_days;
        });
        if (fitting * 4 < static_cast<std::ptrdiff_t>(intervals.size()) * 3) {
            continue;
        }

        // Stable amounts: most within the allowed variation of the typical amount.
        std::vector<std::int64_t> amounts;
        for (const auto& b : list) {
            amounts.push_back(b.amount.cents());
        }
        const std::int64_t typical = median(amounts);
        const std::int64_t allowed = std::max<std::int64_t>(
            100, magnitude(Money::from_cents(typical)) * options.amount_variation_percent / 100);
        const auto stable = std::count_if(amounts.begin(), amounts.end(), [&](std::int64_t a) {
            return (a > typical ? a - typical : typical - a) <= allowed;
        });
        if (stable * 4 < static_cast<std::ptrdiff_t>(amounts.size()) * 3) {
            continue;
        }

        const auto& latest = list.back();
        // Still running: the last booking is not long overdue.
        const int overdue_after =
            period_days(*frequency) + period_days(*frequency) / 2 + match_window_days(*frequency);
        if (days_between(latest.date, as_of) > overdue_after) {
            continue;
        }

        Candidate candidate;
        candidate.account_id = latest.account_id;
        candidate.payee = normalize_spaces(latest.payee);
        candidate.amount = latest.amount;
        std::int64_t tolerance = 0;
        for (const auto a : amounts) {
            const std::int64_t d =
                a > latest.amount.cents() ? a - latest.amount.cents() : latest.amount.cents() - a;
            if (d <= 2 * allowed) {
                tolerance = std::max(tolerance, d);
            }
        }
        candidate.tolerance = Money::from_cents(tolerance);
        candidate.frequency = *frequency;
        candidate.first = list.front().date;
        candidate.last = latest.date;
        candidate.next_due = next_occurrence(latest.date, *frequency, latest.date);
        std::map<Id, int> categories;
        for (const auto& b : list) {
            candidate.transaction_ids.push_back(b.id);
            if (b.category_id) {
                ++categories[*b.category_id];
            }
        }
        int best = 0;
        for (const auto& [id, count] : categories) {
            if (count > best) {
                best = count;
                candidate.category_id = id;
            }
        }
        result.push_back(std::move(candidate));
    }

    std::sort(result.begin(), result.end(), [](const Candidate& a, const Candidate& b) {
        if (a.account_id != b.account_id) {
            return a.account_id < b.account_id;
        }
        if (magnitude(a.amount) != magnitude(b.amount)) {
            return magnitude(a.amount) > magnitude(b.amount);
        }
        return a.payee < b.payee;
    });
    return result;
}

} // namespace finance::core
