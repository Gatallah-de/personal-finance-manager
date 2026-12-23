#include <finance/app/errors.hpp>
#include <finance/app/ledger.hpp>
#include <finance/app/recurring.hpp>
#include <finance/storage/migrations.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

using namespace finance;
using namespace std::chrono;
using core::Frequency;
using core::Money;

namespace {

Money eur(std::int64_t cents) {
    return Money::from_cents(cents);
}

struct Fixture {
    storage::Database db = [] {
        auto d = storage::Database::open_in_memory();
        storage::migrate(d);
        return d;
    }();
    app::Ledger ledger{db};
    app::RecurringService recurring{db};
    int imported = 0;

    Fixture() { ledger.add_account("Girokonto", "DE89370400440532013000"); }

    /// A booking as an import creates it (with a fingerprint).
    core::Id bank(core::Date date, std::int64_t cents, const std::string& payee) {
        core::Transaction t;
        t.account_id = ledger.accounts().front().id;
        t.booking_date = date;
        t.amount = eur(cents);
        t.payee = payee;
        t.fingerprint = "fp" + std::to_string(++imported);
        return storage::TransactionRepository(db).insert(t);
    }

    std::int64_t count() { return static_cast<std::int64_t>(ledger.find_transactions({}).size()); }
};

} // namespace

TEST_CASE("recurring service: add links existing bookings and advances", "[recurring]") {
    Fixture f;
    f.bank(2026y / October / 1, -90000, "HAUSVERWALTUNG MUSTER");
    f.bank(2026y / November / 2, -90000, "Hausverwaltung Muster");
    f.bank(2026y / November / 15, -90000, "Someone else");         // other payee
    f.bank(2026y / December / 1, -85000, "Hausverwaltung Muster"); // other amount

    app::RecurringSpec spec;
    spec.name = "Miete";
    spec.payee_pattern = "hausverwaltung";
    spec.amount = eur(-90000);
    spec.category = "Rent";
    spec.start = 2026y / October / 1;
    auto v = f.recurring.add(spec);
    CHECK(v.bookings == 2);
    CHECK(v.recurring.next_due == 2026y / December / 1);
    CHECK(v.category == "Rent");
    CHECK(v.account == "Girokonto");
    CHECK(v.monthly() == eur(-90000));

    // A tolerance picks up the December booking.
    app::RecurringPatch patch;
    patch.tolerance = eur(5000);
    v = f.recurring.update(v.recurring.id, patch);
    CHECK(v.bookings == 3);
    CHECK(v.recurring.next_due == 2027y / January / 1);

    // A new import is linked by sync.
    f.bank(2026y / December / 30, -90000, "Hausverwaltung Muster"); // January paid early
    CHECK(f.recurring.sync().linked == 1);
    CHECK(f.recurring.get(v.recurring.id).recurring.next_due == 2027y / February / 1);

    // Deleting keeps the transactions.
    f.recurring.remove(v.recurring.id);
    CHECK(f.recurring.list().empty());
    CHECK(f.count() == 5);
    CHECK_THROWS_AS(f.recurring.get(v.recurring.id), app::UserError);
}

TEST_CASE("recurring service: validation", "[recurring]") {
    Fixture f;
    app::RecurringSpec spec;
    spec.name = "X";
    spec.start = 2026y / December / 1;
    CHECK_THROWS_AS(f.recurring.add(spec), app::UserError); // amount 0
    spec.amount = eur(-100);
    spec.category = "Nope";
    CHECK_THROWS_AS(f.recurring.add(spec), app::UserError);
    spec.category = "";
    spec.account = "Nope";
    CHECK_THROWS_AS(f.recurring.add(spec), app::UserError);
    spec.account = "";
    spec.tolerance = eur(-1);
    CHECK_THROWS_AS(f.recurring.add(spec), app::UserError);
    spec.tolerance.reset();
    spec.name = "  ";
    CHECK_THROWS_AS(f.recurring.add(spec), app::UserError);
    CHECK(f.recurring.list().empty());
}

TEST_CASE("recurring service: detect and accept", "[recurring]") {
    Fixture f;
    for (const auto& d :
         {2026y / September / 5, 2026y / October / 5, 2026y / November / 5, 2026y / December / 5}) {
        f.bank(d, -999, "PayPal Europe S.a.r.l. et Cie S.C.A"); // shown as "PayPal"
        f.bank(core::Date{sys_days{d} + days{3}}, -4500, "Telekom Deutschland GmbH");
    }
    auto found = f.recurring.detect();
    REQUIRE(found.size() == 2);
    CHECK(found[0].payee == "Telekom Deutschland");
    CHECK(found[1].payee == "PayPal");

    const auto v = f.recurring.accept(found[0]);
    CHECK(v.bookings == 4);
    CHECK(v.recurring.frequency == Frequency::Monthly);
    CHECK(v.recurring.next_due == 2027y / January / 8);

    // Accepted payments are not suggested again, also when paused.
    found = f.recurring.detect();
    REQUIRE(found.size() == 1);
    CHECK(found[0].payee == "PayPal");
    app::RecurringPatch pause;
    pause.active = false;
    f.recurring.update(v.recurring.id, pause);
    CHECK(f.recurring.detect().size() == 1);

    // The PayPal pattern matches through the cleaned payee name.
    const auto paypal = f.recurring.accept(f.recurring.detect().front());
    CHECK(paypal.bookings == 4);
    f.bank(2027y / January / 5, -999, "PayPal (Europe) S.a r.l. et Cie, S.C.A.");
    CHECK(f.recurring.sync().linked == 1);
    CHECK(f.recurring.detect().empty());
}

TEST_CASE("recurring service: upcoming and overdue", "[recurring]") {
    Fixture f;
    app::RecurringSpec rent;
    rent.name = "Miete";
    rent.amount = eur(-90000);
    rent.start = 2026y / November / 1; // never booked: November is overdue
    f.recurring.add(rent);
    app::RecurringSpec gym;
    gym.name = "Gym";
    gym.amount = eur(-2990);
    gym.frequency = Frequency::Weekly;
    gym.start = 2026y / December / 21;
    f.recurring.add(gym);
    app::RecurringSpec paused = gym;
    paused.name = "Paused";
    const auto p = f.recurring.add(paused);
    app::RecurringPatch off;
    off.active = false;
    f.recurring.update(p.recurring.id, off);

    const auto list = f.recurring.upcoming(2026y / December / 23, 2027y / January / 10);
    // Miete: overdue Nov 1 (shown once), then Jan 1. Gym: Dec 28, Jan 4 (Dec 21 is within
    // the 3-day window, so not yet overdue).
    REQUIRE(list.size() == 5);
    CHECK(list[0].payment.recurring.name == "Miete");
    CHECK(list[0].overdue);
    CHECK(list[0].date == 2026y / November / 1);
    CHECK(list[1].payment.recurring.name == "Gym");
    CHECK(list[1].date == 2026y / December / 21);
    CHECK_FALSE(list[1].overdue);
    CHECK(list[2].date == 2026y / December / 28);
    CHECK(list[3].date == 2027y / January / 1);
    CHECK(list[4].date == 2027y / January / 4);
}

TEST_CASE("recurring service: auto-create and replacement by the import", "[recurring]") {
    Fixture f;
    app::RecurringSpec spec;
    spec.name = "Sparplan";
    spec.payee_pattern = "depot bank";
    spec.amount = eur(-10000);
    spec.category = "Other";
    spec.start = 2026y / October / 15;
    spec.auto_create = true;
    const auto id = f.recurring.add(spec).recurring.id;

    // Dry run books nothing.
    auto created = f.recurring.run(2026y / December / 23, true);
    CHECK(created.size() == 3);
    CHECK(created[0].transaction_id == 0);
    CHECK(f.count() == 0);
    CHECK(f.recurring.get(id).recurring.next_due == 2026y / October / 15);

    created = f.recurring.run(2026y / December / 23);
    REQUIRE(created.size() == 3);
    CHECK(created[2].date == 2026y / December / 15);
    CHECK(f.count() == 3);
    const auto entry = f.ledger.transaction(created[0].transaction_id);
    CHECK(entry.notes == app::RecurringService::auto_note(id));
    CHECK(entry.payee == "Sparplan");
    CHECK(entry.category_id.has_value());
    CHECK(f.recurring.get(id).recurring.next_due == 2027y / January / 15);
    CHECK(f.recurring.get(id).bookings == 3);

    // Running again does nothing until the next occurrence is due.
    CHECK(f.recurring.run(2026y / December / 31).empty());

    // The bank's booking for November replaces the auto-created November entry.
    f.bank(2026y / November / 16, -10000, "DEPOT BANK AG");
    const auto report = f.recurring.sync();
    CHECK(report.linked == 1);
    CHECK(report.replaced == 1);
    CHECK(f.count() == 3);
    CHECK_THROWS(f.ledger.transaction(created[1].transaction_id));
    CHECK(f.recurring.get(id).recurring.next_due == 2027y / January / 15); // never backwards

    // A manual entry without the note is never replaced.
    app::NewTransaction manual;
    manual.date = 2026y / December / 15;
    manual.amount = eur(-10000);
    manual.payee = "Depot Bank";
    const auto kept = f.ledger.add_transaction(manual).id;
    f.bank(2026y / December / 15, -10000, "DEPOT BANK AG");
    const auto second = f.recurring.sync();
    CHECK(second.replaced == 1); // the auto-created December entry, not the manual one
    CHECK_NOTHROW(f.ledger.transaction(kept));
}

TEST_CASE("recurring service: rescheduling", "[recurring]") {
    Fixture f;
    app::RecurringSpec spec;
    spec.name = "Versicherung";
    spec.amount = eur(-24000);
    spec.frequency = Frequency::Yearly;
    spec.start = 2026y / March / 1;
    auto v = f.recurring.add(spec);
    CHECK(v.monthly() == eur(-2000));

    app::RecurringPatch patch;
    patch.frequency = Frequency::Quarterly;
    patch.start = 2026y / January / 1;
    v = f.recurring.update(v.recurring.id, patch);
    CHECK(v.recurring.next_due == 2026y / January / 1);
    CHECK(v.monthly() == eur(-8000));

    app::RecurringPatch skip;
    skip.next_due = 2026y / April / 1; // skip one
    CHECK(f.recurring.update(v.recurring.id, skip).recurring.next_due == 2026y / April / 1);
}
