#pragma once

#include <string>
#include <string_view>

namespace finance::core {

/// A short, readable payee name for lists. The stored payee is never changed: rules, search
/// and exports use the original text, and `tx show` displays both.
///
/// - Any PayPal entity ("PayPal Europe S.a.r.l. et Cie S.C.A", "PAYPAL (EUROPE) ...") becomes
///   "PayPal" (payments with a known merchant already carry the merchant's name).
/// - A trailing "sagt vielen Dank 123456" / "sagt Danke" is removed.
/// - Trailing legal forms are removed: "GmbH + Co. KG", "GmbH & Co. KG", "GmbH", "AG", "e.K.",
///   "S.a.r.l.", "Ltd", "Inc", "AB", ... ("REWE Markt GmbH" -> "REWE Markt").
/// - Whitespace is normalised. A name that would become empty is kept as it is.
///
/// Every step only removes a suffix (or yields "PayPal" for text containing it), so a
/// `contains` rule written from the display name also matches the original payee.
std::string display_payee(std::string_view payee);

} // namespace finance::core
