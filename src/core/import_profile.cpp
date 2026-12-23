#include <finance/core/import_profile.hpp>
#include <finance/core/text.hpp>

#include <array>

namespace finance::core {

namespace {

ImportProfile sparkasse() {
    ImportProfile p;
    p.name = "sparkasse";
    p.label = "Sparkasse, CSV-CAMT V2";
    p.verified = true; // header confirmed against a real export
    p.builtin = true;
    p.delimiter = ';';
    p.date_format = "%d.%m.%y";
    p.numbers = kGermanNumbers;
    p.booking_date = "Buchungstag";
    p.value_date = "Valutadatum";
    p.amount = "Betrag";
    p.payee = "Beguenstigter/Zahlungspflichtiger";
    p.purpose = "Verwendungszweck";
    p.counterparty_iban = "Kontonummer/IBAN";
    p.own_iban = "Auftragskonto";
    p.bank_category = "Kategorie";
    p.booking_text = "Buchungstext";
    p.status = "Info";
    p.pending_marker = "vorgemerkt"; // "Umsatz vorgemerkt" = not yet booked
    return p;
}

// Built from public descriptions of the export format; not yet checked against a real file.
ImportProfile ing() {
    ImportProfile p;
    p.name = "ing";
    p.label = "ING Deutschland, Umsatzanzeige CSV (unverified)";
    p.builtin = true;
    p.delimiter = ';';
    p.date_format = "%d.%m.%Y";
    p.numbers = kGermanNumbers;
    p.booking_date = "Buchung";
    p.value_date = "Wertstellungsdatum";
    p.amount = "Betrag";
    p.payee = "Auftraggeber/Empfänger";
    p.purpose = "Verwendungszweck";
    p.booking_text = "Buchungstext";
    p.bank_category = "Kategorie";
    return p;
}

// Built from public descriptions of the export format; not yet checked against a real file.
ImportProfile dkb() {
    ImportProfile p;
    p.name = "dkb";
    p.label = "DKB, Umsätze CSV since 2023 (unverified)";
    p.builtin = true;
    p.delimiter = ';';
    p.date_format = "%d.%m.%y";
    p.numbers = kGermanNumbers;
    p.booking_date = "Buchungsdatum";
    p.value_date = "Wertstellung";
    p.amount = "Betrag (€)";
    p.payee = "Zahlungsempfänger*in";
    p.payee_incoming = "Zahlungspflichtige*r";
    p.purpose = "Verwendungszweck";
    p.counterparty_iban = "IBAN";
    p.booking_text = "Umsatztyp";
    p.status = "Status";
    p.pending_marker = "vorgemerkt";
    return p;
}

const std::array<ImportProfile, 3>& profiles() {
    static const std::array<ImportProfile, 3> all = {sparkasse(), ing(), dkb()};
    return all;
}

} // namespace

std::span<const ImportProfile> builtin_profiles() {
    return profiles();
}

const ImportProfile* find_builtin_profile(std::string_view name) {
    const std::string wanted = fold_case(trim(name));
    for (const auto& profile : profiles()) {
        if (profile.name == wanted) {
            return &profile;
        }
    }
    return nullptr;
}

std::string validate_profile(const ImportProfile& p) {
    if (trim(p.name).empty()) {
        return "the profile needs a name";
    }
    if (p.delimiter == '\0' || p.delimiter == '\n' || p.delimiter == '\r' ||
        p.delimiter == p.quote) {
        return "invalid delimiter";
    }
    if (p.booking_date.empty()) {
        return "the profile needs a booking date column";
    }
    if (p.amount.empty() && (p.debit.empty() || p.credit.empty())) {
        return "the profile needs an amount column, or both debit and credit columns";
    }
    if (p.payee.empty() && p.purpose.empty()) {
        return "the profile needs a payee or purpose column";
    }
    if (p.date_format.find('%') == std::string::npos) {
        return "invalid date format (use %d, %m, %Y or %y)";
    }
    if (p.numbers.decimal == p.numbers.thousands) {
        return "decimal and thousands separators must differ";
    }
    if (!p.status.empty() && p.pending_marker.empty()) {
        return "a status column needs a pending marker";
    }
    return {};
}

} // namespace finance::core
