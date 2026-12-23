#include "../support/fixtures.hpp"
#include "../support/temp_dir.hpp"
#include <finance/app/paths.hpp>
#include <finance/cli/cli.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sstream>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

namespace {

struct Result {
    int code;
    std::string out;
    std::string err;
};

/// Runs the CLI against a private database in a temporary directory.
class Cli {
public:
    Result operator()(std::vector<std::string> args) {
        args.insert(args.begin(), {"--db", finance::app::path_to_utf8(dir_.path() / "t.db")});
        std::ostringstream out;
        std::ostringstream err;
        const int code = finance::cli::run(args, out, err);
        return {code, out.str(), err.str()};
    }

private:
    finance::test::TempDir dir_;
};

} // namespace

TEST_CASE("cli: version and help do not need a database", "[cli]") {
    std::ostringstream out;
    std::ostringstream err;
    CHECK(finance::cli::run({"--version"}, out, err) == 0);
    CHECK_THAT(out.str(), StartsWith("finance "));
    out.str("");
    CHECK(finance::cli::run({"tx", "add", "--help"}, out, err) == 0);
    CHECK_THAT(out.str(), ContainsSubstring("--expense"));
}

TEST_CASE("cli: end-to-end account and transaction workflow", "[cli]") {
    Cli cli;
    auto r = cli({"account", "add", "Girokonto", "--iban", "DE89 3704 0044 0532 0130 00"});
    REQUIRE(r.code == 0);

    r = cli(
        {"tx", "add", "-e", "12,50", "-p", "REWE Markt", "-c", "Groceries", "-d", "2026-06-03"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("#1  2026-06-03  -12,50 EUR  REWE Markt  [Groceries]"));

    r = cli({"tx", "add", "--amount", "-8.99", "-p",
             "B\xC3\xA4"
             "ckerei",
             "-d", "2026-06-04"});
    REQUIRE(r.code == 0);
    r = cli({"tx", "add", "-i", "2500", "-p", "Employer", "-c", "salary", "-d", "2026-06-01"});
    REQUIRE(r.code == 0);

    r = cli({"tx", "list"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("3 transaction(s), total 2.478,51 EUR"));

    r = cli({"tx", "search", "backerei"});
    CHECK_THAT(r.out, ContainsSubstring("1 transaction(s), total -8,99 EUR"));

    r = cli({"tx", "list", "--uncategorized", "-f", "csv"});
    REQUIRE(r.code == 0);
    CHECK(r.out == "id,date,value_date,account,amount,currency,payee,purpose,counterparty_iban,"
                   "category,notes\n"
                   "2,2026-06-04,,Girokonto,-8.99,EUR,B\xC3\xA4"
                   "ckerei,,,,\n");

    r = cli({"tx", "edit", "2", "-c", "Groceries", "--notes", "Sunday"});
    REQUIRE(r.code == 0);
    r = cli({"tx", "show", "2"});
    CHECK_THAT(r.out, ContainsSubstring("Groceries (manual)"));
    CHECK_THAT(r.out, ContainsSubstring("Sunday"));

    r = cli({"account", "list"});
    CHECK_THAT(r.out, ContainsSubstring("2.478,51")); // German by default

    REQUIRE(cli({"config", "set", "number-format", "en"}).code == 0);
    CHECK_THAT(cli({"account", "list"}).out, ContainsSubstring("2,478.51"));
    REQUIRE(cli({"config", "set", "number-format", "plain"}).code == 0);
    CHECK_THAT(cli({"account", "list"}).out, ContainsSubstring("2478.51"));
    CHECK(cli({"config", "set", "number-format", "fr"}).code == 1);
    REQUIRE(cli({"config", "unset", "number-format"}).code == 0);
    // CSV is machine-readable whatever the display format.
    CHECK_THAT(cli({"tx", "list", "--format", "csv"}).out, ContainsSubstring(",-12.50,"));

    r = cli({"tx", "delete", "1"});
    CHECK(r.code == 0);
    r = cli({"info"});
    CHECK_THAT(r.out, ContainsSubstring("transactions   2"));
}

TEST_CASE("cli: user errors exit with 1 and a message", "[cli]") {
    Cli cli;
    auto r = cli({"tx", "add", "-e", "5", "-p", "X"});
    CHECK(r.code == 1);
    CHECK_THAT(r.err, StartsWith("error: there are no accounts yet"));

    cli({"account", "add", "Giro"});
    r = cli({"tx", "add", "--amount", "1.234", "-p", "X"});
    CHECK(r.code == 1);
    CHECK_THAT(r.err, ContainsSubstring("invalid amount"));

    r = cli({"tx", "add", "-e", "-5", "-p", "X"});
    CHECK(r.code == 1);
    CHECK_THAT(r.err, ContainsSubstring("positive amount"));

    r = cli({"tx", "add", "-e", "5", "-p", "X", "-d", "2026-02-30"});
    CHECK(r.code == 1);
    CHECK_THAT(r.err, ContainsSubstring("invalid date"));

    r = cli({"tx", "edit", "1"});
    CHECK(r.code == 1);

    r = cli({"tx", "show", "42"});
    CHECK(r.code == 1);
    CHECK_THAT(r.err, ContainsSubstring("no transaction with id 42"));
}

TEST_CASE("cli: import, list, map, undo", "[cli][import]") {
    Cli cli;
    REQUIRE(cli({"account", "add", "Girokonto", "--iban", "DE89370400440532013000"}).code == 0);
    REQUIRE(cli({"config", "set", "own-names", "Max Mustermann"}).code == 0);
    const auto file =
        finance::app::path_to_utf8(finance::test::fixture_path("sparkasse_2026-12.csv"));

    auto r = cli({"import", file, "--dry-run"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("Imported    9 new"));
    CHECK_THAT(r.out, ContainsSubstring("Dry run: nothing was saved."));
    CHECK_THAT(cli({"tx", "list"}).out, ContainsSubstring("No transactions"));

    r = cli({"import", file, "-v"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("Spotify "));
    CHECK_THAT(r.out, !ContainsSubstring("Spotify AB")); // display name
    CHECK_THAT(r.out, ContainsSubstring("new (transfer)"));
    CHECK_THAT(r.out, ContainsSubstring("Wohnen (1)"));
    CHECK_THAT(r.out, ContainsSubstring("Saved as import #1"));

    // Lists show the display name; tx show adds the payee as the bank wrote it.
    CHECK_THAT(cli({"tx", "list"}).out, ContainsSubstring("REWE MARKT "));
    CHECK_THAT(cli({"tx", "list"}).out, !ContainsSubstring("GMBH"));
    const auto shown = cli({"tx", "show", "1"}).out;
    CHECK_THAT(shown, ContainsSubstring("payee          Spotify\n"));
    CHECK_THAT(shown, ContainsSubstring("payee (bank)   Spotify AB\n"));
    CHECK_THAT(cli({"tx", "list", "--format", "csv"}).out, ContainsSubstring("REWE MARKT GMBH"));

    r = cli({"import", file});
    CHECK_THAT(r.out, ContainsSubstring("Nothing new to import."));
    CHECK_THAT(r.out, ContainsSubstring("already imported on"));

    r = cli({"category", "map", "sparkasse", "Wohnen", "Rent"});
    CHECK_THAT(r.out, ContainsSubstring("updated 1 imported transaction(s)"));
    CHECK_THAT(cli({"category", "mappings"}).out, ContainsSubstring("Wohnen"));

    CHECK_THAT(cli({"import", "list"}).out, ContainsSubstring("sparkasse_2026-12.csv"));
    CHECK_THAT(cli({"import", "profiles"}).out, ContainsSubstring("built-in, unverified"));
    CHECK_THAT(cli({"import", "profile", "show", "sparkasse"}).out,
               ContainsSubstring("Buchungstag"));

    r = cli({"import", "undo"});
    CHECK_THAT(r.out, ContainsSubstring("9 transaction(s) deleted"));
    CHECK_THAT(cli({"tx", "list"}).out, ContainsSubstring("No transactions"));

    r = cli({"import"});
    CHECK(r.code == 1);
    r = cli({"import", "does-not-exist.csv"});
    CHECK(r.code == 1);
    CHECK_THAT(r.err, ContainsSubstring("cannot open"));
    r = cli({"config", "set", "nonsense", "1"});
    CHECK(r.code == 1);
}

TEST_CASE("cli: without a terminal the UI is not started", "[cli][tui]") {
    Cli cli;
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{}, std::vector<std::string>{"tui"}}) {
        const auto r = cli(args);
        CHECK(r.code == 0);
        CHECK_THAT(r.out, ContainsSubstring("run it in a terminal"));
    }
}

TEST_CASE("cli: rules", "[cli][rules]") {
    Cli cli;
    REQUIRE(cli({"account", "add", "Girokonto", "--iban", "DE89370400440532013000"}).code == 0);
    const auto file =
        finance::app::path_to_utf8(finance::test::fixture_path("sparkasse_2026-12.csv"));
    REQUIRE(cli({"import", file}).code == 0);

    CHECK_THAT(cli({"rule", "list"}).out, ContainsSubstring("No rules yet"));
    CHECK_THAT(cli({"rule", "suggest"}).out, ContainsSubstring("Hausverwaltung Muster"));
    CHECK_THAT(cli({"rule", "test", "miete", "--field", "purpose"}).out,
               ContainsSubstring("1 transaction(s) match"));

    auto r = cli({"rule", "add", "miete", "Rent", "--field", "purpose", "-v"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("Created rule #1: purpose contains \"miete\" -> Rent"));
    CHECK_THAT(r.out, ContainsSubstring("1 transaction(s) were re-categorised"));
    CHECK_THAT(r.out, ContainsSubstring("Hausverwaltung Muster"));

    r = cli({"rule", "add", "rewe", "Shopping", "--max=-10", "--dry-run"});
    CHECK_THAT(r.out, ContainsSubstring("amount <= -10,00"));
    CHECK_THAT(r.out, ContainsSubstring("Dry run"));

    r = cli({"rule", "list"});
    CHECK_THAT(r.out, ContainsSubstring("miete"));
    CHECK_THAT(r.out, ContainsSubstring("Rent"));
    CHECK_THAT(r.out, ContainsSubstring("Uses"));

    CHECK_THAT(cli({"tx", "show", "7"}).out, ContainsSubstring("Rent (rule #1)"));
    CHECK_THAT(cli({"rule", "edit", "1", "--disable"}).out, ContainsSubstring("(disabled)"));
    CHECK_THAT(cli({"rule", "edit", "1"}).err, ContainsSubstring("nothing to change"));
    CHECK_THAT(cli({"rule", "add", "(", "Rent", "--match", "regex"}).err,
               ContainsSubstring("invalid regular expression"));
    CHECK_THAT(cli({"rule", "apply"}).out, ContainsSubstring("Checked 9 transaction(s)"));
    CHECK_THAT(cli({"rule", "delete", "1"}).out, ContainsSubstring("Deleted rule #1"));

    REQUIRE(cli({"tx", "edit", "7", "-c", "Rent"}).code == 0);
    CHECK_THAT(cli({"tx", "show", "7"}).out, ContainsSubstring("Rent (manual)"));
    REQUIRE(cli({"tx", "edit", "7", "--auto"}).code == 0);
    CHECK_THAT(cli({"tx", "show", "7"}).out, ContainsSubstring("category       \n"));
}

TEST_CASE("cli: budgets and reports", "[cli][reports]") {
    Cli cli;
    REQUIRE(cli({"account", "add", "Girokonto", "--iban", "DE89370400440532013000"}).code == 0);
    REQUIRE(cli({"config", "set", "own-names", "Max Mustermann"}).code == 0);
    REQUIRE(cli({"budget", "set", "Groceries", "30", "--from", "2026-12"}).code == 0);
    CHECK(cli({"budget", "set", "Salary", "30"}).code == 1);
    CHECK(cli({"budget", "set", "Groceries", "30", "--from", "12/2026"}).code == 1);

    // Imports warn about budgets at 80 % or more.
    auto r =
        cli({"import",
             finance::app::path_to_utf8(finance::test::fixture_path("sparkasse_2026-12.csv"))});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("Budget warning: Groceries 99 % used in 2026-12"));

    r = cli({"tx", "add", "--expense", "5", "-p", "Kiosk", "-c", "Groceries", "-d", "2026-12-20"});
    CHECK_THAT(r.out, ContainsSubstring("Budget exceeded: Groceries"));
    r = cli(
        {"tx", "add", "--expense", "5", "-p", "Kino", "-c", "Entertainment", "-d", "2026-12-20"});
    CHECK_THAT(r.out, !ContainsSubstring("Budget")); // only the category just booked

    r = cli({"report", "--month", "2026-12"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("December 2026 (EUR)"));
    CHECK_THAT(r.out, ContainsSubstring("Income     1.250,00"));
    CHECK_THAT(r.out, ContainsSubstring("Spending by category"));
    CHECK_THAT(r.out, ContainsSubstring("Transfers between own accounts"));
    CHECK_THAT(r.out, ContainsSubstring("EXCEEDED"));

    r = cli({"report", "-m", "2026-12", "--format", "csv"});
    CHECK_THAT(r.out, StartsWith("type,category,amount,count,share_percent,previous_month\n"));
    CHECK_THAT(r.out, ContainsSubstring("total,income,1250.00,,,0.00"));

    r = cli({"report", "top", "-m", "2026-12", "--limit", "1"});
    CHECK_THAT(r.out, ContainsSubstring("1  Uncategorised  -1.239,51"));
    CHECK_THAT(cli({"report", "top", "--year", "2026", "-f", "csv"}).out,
               StartsWith("category,amount,share_percent,count\n"));

    r = cli({"report", "trend", "--to", "2026-12", "-n", "3", "-f", "csv"});
    CHECK(r.out == "month,income,spending,net\n2026-10,0.00,0.00,0.00\n"
                   "2026-11,0.00,0.00,0.00\n2026-12,1250.00,-1289.30,-39.30\n");
    CHECK(cli({"report", "--month", "2026-13"}).code == 1);

    CHECK_THAT(cli({"budget", "list", "-m", "2026-12"}).out, ContainsSubstring("Groceries"));
    CHECK_THAT(cli({"budget", "list", "--all"}).out, ContainsSubstring("2026-12"));
    REQUIRE(cli({"budget", "rm", "Groceries"}).code == 0);
    CHECK_THAT(cli({"budget", "list", "-m", "2026-12"}).out, ContainsSubstring("No budgets"));
}

TEST_CASE("cli: recurring payments", "[cli][recurring]") {
    Cli cli;
    REQUIRE(cli({"account", "add", "Girokonto", "--iban", "DE89370400440532013000"}).code == 0);
    for (const std::string m : {"09", "10", "11", "12"}) {
        REQUIRE(
            cli({"tx", "add", "-e", "9,99", "-p", "Spotify AB", "-d", "2026-" + m + "-05"}).code ==
            0);
        REQUIRE(cli({"tx", "add", "-e", "45", "-p", "Telekom", "-d", "2026-" + m + "-10"}).code ==
                0);
    }
    auto r = cli({"recurring", "detect"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("1  Telekom"));
    CHECK_THAT(r.out, ContainsSubstring("2  Spotify"));
    CHECK(cli({"recurring", "detect", "--accept", "3"}).code == 1);
    r = cli({"recurring", "detect", "--accept", "2"});
    CHECK_THAT(r.out, ContainsSubstring("Added #1  Spotify  -9,99 monthly, next due 2027-01-05"));

    r = cli({"recurring", "add", "Sparplan", "-e", "100", "--start", "2026-12-15", "--auto", "-c",
             "Other"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("Added recurring payment #2"));
    CHECK(cli({"recurring", "add", "X", "--start", "2026-12-15"}).code == 1); // no amount
    CHECK(cli({"recurring", "add", "X", "-e", "1", "--every", "daily"}).code == 1);

    r = cli({"recurring", "run", "--until", "2026-12-31", "--dry-run"});
    CHECK_THAT(r.out, ContainsSubstring("Would book 2026-12-15  -100,00  Sparplan"));
    r = cli({"recurring", "run", "--until", "2026-12-31"});
    CHECK_THAT(r.out, ContainsSubstring("Booked 2026-12-15"));
    CHECK_THAT(cli({"recurring", "run", "--until", "2026-12-31"}).out,
               ContainsSubstring("Nothing due."));

    r = cli({"recurring", "list"});
    CHECK_THAT(r.out, ContainsSubstring("Spotify"));
    CHECK_THAT(r.out, ContainsSubstring("auto"));
    CHECK_THAT(r.out, ContainsSubstring("Per month: income 0,00, payments -109,99"));

    r = cli({"recurring", "show", "1"});
    CHECK_THAT(r.out, ContainsSubstring("bookings   4, last 2026-12-05"));
    CHECK_THAT(r.out, ContainsSubstring("Spotify AB"));

    r = cli({"recurring", "edit", "1", "--pause"});
    CHECK_THAT(r.out, ContainsSubstring("paused"));
    CHECK_THAT(cli({"recurring", "list"}).out, !ContainsSubstring("Spotify"));
    CHECK_THAT(cli({"recurring", "list", "--all"}).out, ContainsSubstring("Spotify"));
    CHECK(cli({"recurring", "edit", "1", "--pause", "--resume"}).code != 0);

    r = cli({"recurring", "upcoming", "--days", "3660", "--format", "csv"});
    CHECK_THAT(r.out, StartsWith("date,name,amount,account,category,status\n"));
    CHECK_THAT(r.out, ContainsSubstring("2027-01-15,Sparplan,-100.00,Girokonto,Other,"));

    REQUIRE(cli({"recurring", "rm", "1"}).code == 0);
    CHECK_THAT(cli({"tx", "list"}).out, ContainsSubstring("Spotify")); // the bookings stay
    CHECK(cli({"recurring", "show", "1"}).code == 1);
}

TEST_CASE("cli: custom import profile", "[cli][import]") {
    Cli cli;
    auto r = cli({"import", "profile", "add", "mybank", "--delimiter", ",", "--decimal", ".",
                  "--thousands", "", "--date-format", "%Y-%m-%d", "--col-date", "Date",
                  "--col-amount", "Amount", "--col-payee", "Name"});
    REQUIRE(r.code == 0);
    CHECK_THAT(cli({"import", "profile", "show", "mybank"}).out, ContainsSubstring("user-defined"));
    r = cli({"import", "profile", "add", "bad", "--col-date", "Date"}); // no amount column
    CHECK(r.code == 1);
    CHECK(cli({"import", "profile", "rm", "mybank"}).code == 0);
}

TEST_CASE("cli: syntax errors are reported by the parser", "[cli]") {
    Cli cli;
    auto r = cli({"tx", "add", "-e", "5", "-i", "5", "-p", "X"}); // mutually exclusive
    CHECK(r.code != 0);
    r = cli({"bogus"});
    CHECK(r.code != 0);
    r = cli({"tx", "list", "--format", "xml"});
    CHECK(r.code != 0);
}
