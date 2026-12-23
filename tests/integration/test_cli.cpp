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
    CHECK_THAT(r.out, ContainsSubstring("#1  2026-06-03  -12.50 EUR  REWE Markt  [Groceries]"));

    r = cli({"tx", "add", "--amount", "-8.99", "-p",
             "B\xC3\xA4"
             "ckerei",
             "-d", "2026-06-04"});
    REQUIRE(r.code == 0);
    r = cli({"tx", "add", "-i", "2500", "-p", "Employer", "-c", "salary", "-d", "2026-06-01"});
    REQUIRE(r.code == 0);

    r = cli({"tx", "list"});
    REQUIRE(r.code == 0);
    CHECK_THAT(r.out, ContainsSubstring("3 transaction(s), total 2478.51 EUR"));

    r = cli({"tx", "search", "backerei"});
    CHECK_THAT(r.out, ContainsSubstring("1 transaction(s), total -8.99 EUR"));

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
    CHECK_THAT(r.out, ContainsSubstring("2478.51"));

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

TEST_CASE("cli: syntax errors are reported by the parser", "[cli]") {
    Cli cli;
    auto r = cli({"tx", "add", "-e", "5", "-i", "5", "-p", "X"}); // mutually exclusive
    CHECK(r.code != 0);
    r = cli({"bogus"});
    CHECK(r.code != 0);
    r = cli({"tx", "list", "--format", "xml"});
    CHECK(r.code != 0);
}
