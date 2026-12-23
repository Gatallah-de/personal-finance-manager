#include <finance/core/rules.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <stdexcept>

using namespace finance::core;

namespace {

Rule make_rule(std::string pattern, MatchType match = MatchType::Contains,
               RuleField field = RuleField::Any) {
    Rule rule;
    rule.id = 1;
    rule.pattern = std::move(pattern);
    rule.match = match;
    rule.field = field;
    rule.category_id = 10;
    return rule;
}

RuleSubject subject(std::string_view payee, std::string_view purpose = "",
                    std::int64_t cents = -1000, Id account = 1) {
    return {account, Money::from_cents(cents), payee, purpose};
}

bool matches(const Rule& rule, const RuleSubject& s) {
    return CompiledRule(rule).matches(s);
}

} // namespace

TEST_CASE("rules: contains ignores case, umlaut case and spacing", "[core][rules]") {
    const auto rule = make_rule("rewe  markt");
    CHECK(matches(rule, subject("REWE MARKT GMBH")));
    CHECK(matches(rule, subject("Rewe   Markt")));
    CHECK_FALSE(matches(rule, subject("REWE")));
    CHECK(matches(make_rule("bäckerei"), subject("BÄCKEREI SCHÄFER")));
    CHECK(matches(make_rule("BÄCKEREI"), subject("bäckerei")));
}

TEST_CASE("rules: equals compares the whole normalised text", "[core][rules]") {
    const auto rule = make_rule("rewe", MatchType::Equals);
    CHECK(matches(rule, subject(" Rewe ")));
    CHECK_FALSE(matches(rule, subject("REWE MARKT")));
}

TEST_CASE("rules: regular expressions", "[core][rules]") {
    CHECK(matches(make_rule("^(rewe|edeka)\\b", MatchType::Regex), subject("EDEKA Center")));
    CHECK_FALSE(matches(make_rule("^(rewe|edeka)\\b", MatchType::Regex), subject("XEDEKA")));
    // "." is one character even for umlauts; uppercase umlauts in the pattern are folded.
    CHECK(matches(make_rule("^b.ckerei", MatchType::Regex), subject("Bäckerei")));
    CHECK(matches(make_rule("SCHÄFER$", MatchType::Regex), subject("Bäckerei Schäfer")));
    // Escapes keep their meaning (\D is not turned into \d).
    CHECK(matches(make_rule("^\\D+$", MatchType::Regex), subject("Spotify")));
    CHECK_FALSE(matches(make_rule("^\\D+$", MatchType::Regex), subject("Shop 24")));
    CHECK(matches(make_rule("\\d{4}-12-05", MatchType::Regex, RuleField::Purpose),
                  subject("x", "2026-12-05T10:15")));
}

TEST_CASE("rules: field selection", "[core][rules]") {
    const auto payee = make_rule("miete", MatchType::Contains, RuleField::Payee);
    const auto purpose = make_rule("miete", MatchType::Contains, RuleField::Purpose);
    const auto any = make_rule("miete");
    const auto s = subject("Hausverwaltung", "Miete Dezember");
    CHECK_FALSE(matches(payee, s));
    CHECK(matches(purpose, s));
    CHECK(matches(any, s));
}

TEST_CASE("rules: signed, inclusive amount bounds and account restriction", "[core][rules]") {
    auto rule = make_rule("amazon");
    rule.max_amount = Money::from_cents(-10000); // spending of 100.00 or more
    CHECK(matches(rule, subject("Amazon", "", -10000)));
    CHECK(matches(rule, subject("Amazon", "", -25000)));
    CHECK_FALSE(matches(rule, subject("Amazon", "", -9999)));
    CHECK_FALSE(matches(rule, subject("Amazon", "", 15000))); // refund

    rule.max_amount.reset();
    rule.min_amount = Money::from_cents(0); // incoming only
    CHECK(matches(rule, subject("Amazon", "", 500)));
    CHECK_FALSE(matches(rule, subject("Amazon", "", -500)));

    rule.min_amount.reset();
    rule.account_id = 2;
    CHECK_FALSE(matches(rule, subject("Amazon", "", -500, 1)));
    CHECK(matches(rule, subject("Amazon", "", -500, 2)));
}

TEST_CASE("rules: validation", "[core][rules]") {
    CHECK(validate_rule(make_rule("ok")).empty());
    CHECK_THAT(validate_rule(make_rule("  ")), Catch::Matchers::ContainsSubstring("empty"));
    CHECK_THAT(validate_rule(make_rule("[", MatchType::Regex)),
               Catch::Matchers::ContainsSubstring("regular expression"));
    CHECK(validate_rule(make_rule("[", MatchType::Contains)).empty()); // literal text
    auto rule = make_rule("x");
    rule.min_amount = Money::from_cents(100);
    rule.max_amount = Money::from_cents(-100);
    CHECK_THAT(validate_rule(rule), Catch::Matchers::ContainsSubstring("minimum"));
    CHECK_THROWS_AS(CompiledRule(make_rule("(", MatchType::Regex)), std::invalid_argument);
}

TEST_CASE("rules: evaluation order and disabled rules", "[core][rules]") {
    auto general = make_rule("rewe");
    general.id = 1;
    general.category_id = 100;
    auto specific = make_rule("rewe");
    specific.id = 2;
    specific.category_id = 200;
    specific.max_amount = Money::from_cents(-5000);

    // Same priority: lower id first.
    RuleSet same({specific, general});
    CHECK(same.first_match(subject("REWE", "", -8000))->id == 1);

    // Lower priority number first.
    specific.priority = 10;
    RuleSet ordered({general, specific});
    CHECK(ordered.first_match(subject("REWE", "", -8000))->id == 2);
    CHECK(ordered.first_match(subject("REWE", "", -2000))->id == 1); // amount excludes #2
    CHECK(ordered.first_match(subject("EDEKA")) == nullptr);

    specific.enabled = false;
    RuleSet with_disabled({general, specific});
    CHECK(with_disabled.first_match(subject("REWE", "", -8000))->id == 1);
    CHECK(RuleSet().empty());
}

TEST_CASE("rules: field and match names", "[core][rules]") {
    CHECK(parse_rule_field("PAYEE") == RuleField::Payee);
    CHECK(parse_match_type(" regex ") == MatchType::Regex);
    CHECK_FALSE(parse_match_type("glob"));
    CHECK(to_string(RuleField::Purpose) == "purpose");
    CHECK(to_string(MatchType::Equals) == "equals");
}
