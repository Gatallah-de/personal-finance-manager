#pragma once

#include <finance/core/recurring.hpp>
#include <finance/storage/database.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace finance::storage {

/// A transaction as needed for matching and detection.
struct RecurringBooking {
    core::Id id = 0;
    core::Id account_id = 0;
    core::Date date{};
    core::Money amount;
    std::string payee;
    std::optional<core::Id> category_id;
    std::optional<core::Id> recurring_id;
    bool imported = false; // has a fingerprint (came from a bank export)
    std::string notes;
};

struct RecurringStats {
    std::int64_t count = 0;
    std::optional<core::Date> last;
};

class RecurringRepository {
public:
    explicit RecurringRepository(Database& db) : db_(db) {}

    /// Inserts and returns the new id (the `id` field of the argument is ignored).
    core::Id insert(const core::Recurring& recurring);
    void update(const core::Recurring& recurring);
    /// Deletes; linked transactions stay and lose the link.
    void remove(core::Id id);
    [[nodiscard]] std::optional<core::Recurring> find(core::Id id);
    /// By next due date, then name.
    [[nodiscard]] std::vector<core::Recurring> list();
    void set_next_due(core::Id id, core::Date next_due);

    /// Bookings of one account (all accounts if none), oldest first. With `unlinked_only`, only
    /// those not linked to a recurring payment.
    [[nodiscard]] std::vector<RecurringBooking> bookings(std::optional<core::Id> account_id,
                                                         bool unlinked_only);
    /// Bookings linked to a recurring payment, oldest first.
    [[nodiscard]] std::vector<RecurringBooking> linked(core::Id recurring_id);
    void link(core::Id transaction_id, std::optional<core::Id> recurring_id);
    /// How many bookings each recurring payment has and the date of the latest.
    [[nodiscard]] std::map<core::Id, RecurringStats> stats();

private:
    Database& db_;
};

} // namespace finance::storage
