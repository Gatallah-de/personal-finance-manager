#include <finance/storage/recurring_repository.hpp>

#include <string>

namespace finance::storage {

namespace {

constexpr std::string_view kColumns = "id, name, account_id, category_id, amount_cents, "
                                      "tolerance_cents, payee_pattern, frequency, anchor_date, "
                                      "next_due, auto_create, active";

core::Date read_date(const std::string& text, core::Id id) {
    const auto date = core::parse_iso_date(text);
    if (!date) {
        throw DatabaseError("invalid date in database: recurring " + std::to_string(id), 0);
    }
    return *date;
}

core::Recurring read_recurring(const Statement& row) {
    core::Recurring r;
    r.id = row.column_int64(0);
    r.name = row.column_text(1);
    r.account_id = row.column_int64(2);
    r.category_id = row.column_optional_int64(3);
    r.amount = core::Money::from_cents(row.column_int64(4));
    r.tolerance = core::Money::from_cents(row.column_int64(5));
    r.payee_pattern = row.column_text(6);
    const auto frequency = core::parse_frequency(row.column_text(7));
    if (!frequency) {
        throw DatabaseError("invalid frequency in database: recurring " + std::to_string(r.id), 0);
    }
    r.frequency = *frequency;
    r.anchor = read_date(row.column_text(8), r.id);
    r.next_due = read_date(row.column_text(9), r.id);
    r.auto_create = row.column_int64(10) != 0;
    r.active = row.column_int64(11) != 0;
    return r;
}

// Binds the 11 data columns (everything except id) starting at parameter 1.
void bind_fields(Statement& statement, const core::Recurring& r) {
    statement.bind(1, r.name)
        .bind(2, r.account_id)
        .bind(3, r.category_id)
        .bind(4, r.amount.cents())
        .bind(5, r.tolerance.cents())
        .bind(6, r.payee_pattern)
        .bind(7, core::to_string(r.frequency))
        .bind(8, core::format_iso_date(r.anchor))
        .bind(9, core::format_iso_date(r.next_due))
        .bind(10, static_cast<std::int64_t>(r.auto_create ? 1 : 0))
        .bind(11, static_cast<std::int64_t>(r.active ? 1 : 0));
}

std::vector<RecurringBooking> read_bookings(Statement& statement) {
    std::vector<RecurringBooking> result;
    while (statement.step()) {
        RecurringBooking b;
        b.id = statement.column_int64(0);
        b.account_id = statement.column_int64(1);
        const auto date = core::parse_iso_date(statement.column_text(2));
        if (!date) {
            throw DatabaseError("invalid date in database: transaction " + std::to_string(b.id), 0);
        }
        b.date = *date;
        b.amount = core::Money::from_cents(statement.column_int64(3));
        b.payee = statement.column_text(4);
        b.category_id = statement.column_optional_int64(5);
        b.recurring_id = statement.column_optional_int64(6);
        b.imported = !statement.column_is_null(7);
        b.notes = statement.column_text(8);
        result.push_back(std::move(b));
    }
    return result;
}

constexpr std::string_view kBookingColumns =
    "id, account_id, booking_date, amount_cents, payee, category_id, recurring_id, fingerprint, "
    "notes";

} // namespace

core::Id RecurringRepository::insert(const core::Recurring& recurring) {
    auto statement = db_.prepare(R"sql(
        INSERT INTO recurring (name, account_id, category_id, amount_cents, tolerance_cents,
                               payee_pattern, frequency, anchor_date, next_due, auto_create,
                               active)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?))sql");
    bind_fields(statement, recurring);
    statement.run();
    return db_.last_insert_rowid();
}

void RecurringRepository::update(const core::Recurring& recurring) {
    auto statement = db_.prepare(R"sql(
        UPDATE recurring
           SET name = ?, account_id = ?, category_id = ?, amount_cents = ?, tolerance_cents = ?,
               payee_pattern = ?, frequency = ?, anchor_date = ?, next_due = ?, auto_create = ?,
               active = ?
         WHERE id = ?)sql");
    bind_fields(statement, recurring);
    statement.bind(12, recurring.id);
    statement.run();
}

void RecurringRepository::remove(core::Id id) {
    db_.prepare("DELETE FROM recurring WHERE id = ?").bind(1, id).run();
}

std::optional<core::Recurring> RecurringRepository::find(core::Id id) {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM recurring WHERE id = ?");
    statement.bind(1, id);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_recurring(statement);
}

std::vector<core::Recurring> RecurringRepository::list() {
    auto statement = db_.prepare("SELECT " + std::string(kColumns) +
                                 " FROM recurring ORDER BY next_due, name COLLATE NOCASE, id");
    std::vector<core::Recurring> result;
    while (statement.step()) {
        result.push_back(read_recurring(statement));
    }
    return result;
}

void RecurringRepository::set_next_due(core::Id id, core::Date next_due) {
    db_.prepare("UPDATE recurring SET next_due = ? WHERE id = ?")
        .bind(1, core::format_iso_date(next_due))
        .bind(2, id)
        .run();
}

std::vector<RecurringBooking> RecurringRepository::bookings(std::optional<core::Id> account_id,
                                                            bool unlinked_only) {
    std::string sql = "SELECT " + std::string(kBookingColumns) + " FROM transactions WHERE 1";
    if (account_id) {
        sql += " AND account_id = ?1";
    }
    if (unlinked_only) {
        sql += " AND recurring_id IS NULL";
    }
    sql += " ORDER BY booking_date, id";
    auto statement = db_.prepare(sql);
    if (account_id) {
        statement.bind(1, *account_id);
    }
    return read_bookings(statement);
}

std::vector<RecurringBooking> RecurringRepository::linked(core::Id recurring_id) {
    auto statement = db_.prepare("SELECT " + std::string(kBookingColumns) +
                                 " FROM transactions WHERE recurring_id = ? "
                                 "ORDER BY booking_date, id");
    statement.bind(1, recurring_id);
    return read_bookings(statement);
}

void RecurringRepository::link(core::Id transaction_id, std::optional<core::Id> recurring_id) {
    db_.prepare("UPDATE transactions SET recurring_id = ? WHERE id = ?")
        .bind(1, recurring_id)
        .bind(2, transaction_id)
        .run();
}

std::map<core::Id, RecurringStats> RecurringRepository::stats() {
    auto statement = db_.prepare("SELECT recurring_id, count(*), max(booking_date) "
                                 "FROM transactions WHERE recurring_id IS NOT NULL "
                                 "GROUP BY recurring_id");
    std::map<core::Id, RecurringStats> result;
    while (statement.step()) {
        result[statement.column_int64(0)] = {statement.column_int64(1),
                                             core::parse_iso_date(statement.column_text(2))};
    }
    return result;
}

} // namespace finance::storage
