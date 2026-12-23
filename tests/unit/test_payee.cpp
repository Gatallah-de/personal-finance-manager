#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>

#include <catch2/catch_test_macros.hpp>

using finance::core::display_payee;

TEST_CASE("display_payee: PayPal entities", "[core][payee]") {
    CHECK(display_payee("PayPal Europe S.a.r.l. et Cie S.C.A") == "PayPal");
    CHECK(display_payee("PAYPAL (EUROPE) S.A R.L. ET CIE, S.C.A.") == "PayPal");
    CHECK(display_payee("PayPal (Europe) S.\xC3\xA0 r.l. et Cie, S.C.A.") == "PayPal");
    CHECK(display_payee("paypal") == "PayPal");
}

TEST_CASE("display_payee: card terminal thanks", "[core][payee]") {
    CHECK(display_payee("EDEKA Center sagt vielen Dank 1234567") == "EDEKA Center");
    CHECK(display_payee("REWE SAGT DANKE 12345678") == "REWE");
    CHECK(display_payee("ARAL Tankstelle sagt Danke") == "ARAL Tankstelle");
    CHECK(display_payee("Kaufland sagt vielen Dank 12 345") == "Kaufland");
    // Only at the end, and never the whole name.
    CHECK(display_payee("Sagt Danke GmbH") == "Sagt Danke");
    CHECK(display_payee("X sagt vielen Dank und tschuess") == "X sagt vielen Dank und tschuess");
}

TEST_CASE("display_payee: legal forms", "[core][payee]") {
    CHECK(display_payee("dm-drogerie markt GmbH + Co. KG") == "dm-drogerie markt");
    CHECK(display_payee("Lidl Vertriebs GmbH & Co. KG") == "Lidl Vertriebs");
    CHECK(display_payee("Muster GmbH u. Co. KG") == "Muster");
    CHECK(display_payee("REWE MARKT GMBH") == "REWE MARKT");
    CHECK(display_payee("Deutsche Bahn AG") == "Deutsche Bahn");
    CHECK(display_payee("Spotify AB") == "Spotify");
    CHECK(display_payee("Amazon EU S.a.r.l.") == "Amazon EU");
    CHECK(display_payee("Netflix International B.V.") == "Netflix International");
    CHECK(display_payee("Hans Meier e.K.") == "Hans Meier");
    CHECK(display_payee("Start UG (haftungsbeschr\xC3\xA4nkt)") == "Start");
    CHECK(display_payee("Beispiel Holding SE & Co. KGaA") == "Beispiel Holding");
    CHECK(display_payee("Muster GmbH, ") == "Muster");
    // Never empty, never touching the middle of a name.
    CHECK(display_payee("GmbH") == "GmbH");
    CHECK(display_payee("AG Immobilien") == "AG Immobilien");
    CHECK(display_payee("Max Mustermann") == "Max Mustermann");
}

TEST_CASE("display_payee: whitespace and empty input", "[core][payee]") {
    CHECK(display_payee("  REWE   Markt  ") == "REWE Markt");
    CHECK(display_payee("") == "");
    CHECK(display_payee("ABSCHLUSS") == "ABSCHLUSS");
}

TEST_CASE("display_payee: the display name is contained in the original", "[core][payee]") {
    using finance::core::find_folded;
    for (const char* original :
         {"dm-drogerie markt GmbH + Co. KG", "EDEKA Center sagt vielen Dank 1234567",
          "PAYPAL (EUROPE) S.A R.L. ET CIE, S.C.A.", "Hans  Meier e.K."}) {
        CAPTURE(original);
        const std::string normalized = finance::core::normalize_spaces(original);
        CHECK(find_folded(normalized, display_payee(original)) != std::string_view::npos);
    }
}
