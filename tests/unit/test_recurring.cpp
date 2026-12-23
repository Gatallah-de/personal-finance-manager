#include <finance/core/recurring.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace finance;
using namespace std::chrono;
using core::Frequency;
using core::Money;

namespace {

core::DetectionInput booking(core::Id id, core::Date date, std::int64_t cents, std::string payee,
                             core::Id account = 1) {
    return {id, account, date, Money::from_cents(cents), std::move(payee), std::nullopt};
}

} // namespace

TEST_CASE("recurring: frequencies parse", "[recurring]") {
    CHECK(core::parse_frequency(" Monthly ") == Frequency::Monthly);
    CHECK(core::parse_frequency("yearly") == Frequency::Yearly);
    CHECK_FALSE(core::parse_frequency("daily"));
    CHECK(core::to_string(Frequency::Quarterly) == "quarterly");
}

TEST_CASE("recurring: occurrences keep the anchor day", "[recurring]") {
    const core::Date jan31 = 2026y / January / 31;
    CHECK(core::occurrence(jan31, Frequency::Monthly, 1) == 2026y / February / 28);
    CHECK(core::occurrence(jan31, Frequency::Monthly, 2) == 2026y / March / 31);
    CHECK(core::occurrence(jan31, Frequency::Quarterly, 1) == 2026y / April / 30);
    CHECK(core::occurrence(2024y / February / 29, Frequency::Yearly, 1) == 2025y / February / 28);
    CHECK(core::occurrence(2026y / December / 28, Frequency::Weekly, 1) == 2027y / January / 4);

    const core::Date anchor = 2026y / January / 15;
    CHECK(core::next_occurrence(anchor, Frequency::Monthly, 2026y / January / 1) == anchor);
    CHECK(core::next_occurrence(anchor, Frequency::Monthly, anchor) == 2026y / February / 15);
    CHECK(core::next_occurrence(anchor, Frequency::Monthly, 2026y / June / 20) ==
          2026y / July / 15);
    CHECK(core::next_occurrence(anchor, Frequency::Yearly, 2030y / March / 1) ==
          2031y / January / 15);

    // A booking a few days early or late pays the nearest occurrence.
    CHECK(core::nearest_occurrence(anchor, Frequency::Monthly, 2026y / June / 12) ==
          2026y / June / 15);
    CHECK(core::nearest_occurrence(anchor, Frequency::Monthly, 2026y / June / 18) ==
          2026y / June / 15);
    CHECK(core::nearest_occurrence(anchor, Frequency::Monthly, 2026y / July / 2) ==
          2026y / July / 15);
}

TEST_CASE("recurring: matching payee and amount", "[recurring]") {
    CHECK(core::payee_matches("spotify", "PayPal Spotify  AB"));
    CHECK(core::payee_matches("Hausverwaltung", "HAUSVERWALTUNG MUSTER"));
    CHECK_FALSE(core::payee_matches("", "anything"));
    CHECK_FALSE(core::payee_matches("netflix", "Spotify"));

    core::Recurring r;
    r.amount = Money::from_cents(-999);
    r.tolerance = Money::from_cents(100);
    CHECK(core::amount_matches(r, Money::from_cents(-1099)));
    CHECK(core::amount_matches(r, Money::from_cents(-899)));
    CHECK_FALSE(core::amount_matches(r, Money::from_cents(-1100)));
    CHECK_FALSE(core::amount_matches(r, Money::from_cents(999))); // refund, other sign
}

TEST_CASE("recurring: detection finds regular series", "[recurring]") {
    std::vector<core::DetectionInput> in;
    core::Id id = 0;
    // Rent on the 1st, shifted by weekends.
    for (const auto& d : {2026y / July / 1, 2026y / August / 3, 2026y / September / 1,
                          2026y / October / 1, 2026y / November / 2, 2026y / December / 1}) {
        in.push_back(booking(++id, d, -90000, "Hausverwaltung Muster"));
    }
    // Spotify, price change in October.
    for (const auto& d : {2026y / August / 5, 2026y / September / 5, 2026y / October / 5,
                          2026y / November / 5, 2026y / December / 5}) {
        in.push_back(booking(++id, d, d < 2026y / October / 1 ? -999 : -1099, "Spotify"));
    }
    // Groceries: frequent, irregular, varying amounts.
    for (unsigned d = 1; d <= 28; d += 3) {
        in.push_back(booking(++id, 2026y / December / std::chrono::day{d},
                             -1000 - static_cast<std::int64_t>(d) * 137, "REWE"));
    }
    // A cancelled gym membership: monthly until July.
    for (const auto& d :
         {2026y / April / 10, 2026y / May / 10, 2026y / June / 10, 2026y / July / 10}) {
        in.push_back(booking(++id, d, -2990, "Fitness Studio"));
    }
    // Only twice: not enough for monthly.
    in.push_back(booking(++id, 2026y / November / 20, -500, "Zeitung"));
    in.push_back(booking(++id, 2026y / December / 20, -500, "Zeitung"));
    // Yearly insurance: two bookings are enough.
    in.push_back(booking(++id, 2025y / March / 1, -24000, "HUK Versicherung"));
    in.push_back(booking(++id, 2026y / March / 2, -25200, "HUK Versicherung"));
    // Weekly pocket money, as income on another account.
    for (int week = 0; week < 6; ++week) {
        in.push_back(booking(++id, core::occurrence(2026y / November / 20, Frequency::Weekly, week),
                             2000, "Oma", 2));
    }

    const auto found = core::detect_recurring(in, 2026y / December / 28);
    REQUIRE(found.size() == 4);

    CHECK(found[0].payee == "Hausverwaltung Muster"); // account 1, largest first
    CHECK(found[0].frequency == Frequency::Monthly);
    CHECK(found[0].amount == Money::from_cents(-90000));
    CHECK(found[0].tolerance.is_zero());
    CHECK(found[0].transaction_ids.size() == 6);
    CHECK(found[0].next_due == 2027y / January / 1);

    CHECK(found[1].payee == "HUK Versicherung");
    CHECK(found[1].frequency == Frequency::Yearly);
    CHECK(found[1].amount == Money::from_cents(-25200));
    CHECK(found[1].tolerance == Money::from_cents(1200));

    CHECK(found[2].payee == "Spotify");
    CHECK(found[2].amount == Money::from_cents(-1099)); // the latest price
    CHECK(found[2].tolerance == Money::from_cents(100));
    CHECK(found[2].next_due == 2027y / January / 5);

    CHECK(found[3].payee == "Oma");
    CHECK(found[3].account_id == 2);
    CHECK(found[3].frequency == Frequency::Weekly);
}

TEST_CASE("recurring: detection tolerates one late booking but not chaos", "[recurring]") {
    std::vector<core::DetectionInput> in;
    core::Id id = 0;
    // Monthly with one skipped month (a 61-day gap among five intervals).
    for (const auto& d : {2026y / June / 15, 2026y / July / 15, 2026y / August / 15,
                          2026y / October / 15, 2026y / November / 15, 2026y / December / 15}) {
        in.push_back(booking(++id, d, -4500, "Telekom"));
    }
    // Same payee with wildly varying amounts: not a subscription.
    for (const auto& d :
         {2026y / September / 3, 2026y / October / 3, 2026y / November / 3, 2026y / December / 3}) {
        in.push_back(booking(++id, d, d == 2026y / October / 3 ? -30000 : -1500, "Amazon"));
    }
    for (const auto& d : {2026y / September / 10, 2026y / October / 10, 2026y / November / 10,
                          2026y / December / 10}) {
        const auto m = static_cast<std::int64_t>(unsigned(d.month()));
        in.push_back(booking(++id, d, -1000 * m * m, "Ebay"));
    }
    const auto found = core::detect_recurring(in, 2026y / December / 20);
    REQUIRE(found.size() == 2);
    CHECK(found[0].payee == "Telekom");
    CHECK(found[1].payee == "Amazon"); // three of four amounts agree
    CHECK(found[1].amount == Money::from_cents(-1500));
    CHECK(found[1].tolerance.is_zero()); // the outlier does not widen the tolerance
}
