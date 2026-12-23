#pragma once

#include <finance/core/encoding.hpp>
#include <finance/core/money.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace finance::core {

/// Describes one bank's CSV export. Columns are found by header name (case-insensitive), so
/// column order and extra columns do not matter, and the header row is located
/// automatically (exports often start with a few lines of account metadata).
///
/// Required: `booking_date`, and either `amount` or `debit`/`credit`, and at least one of
/// `payee`/`purpose` present in the file. Every other column is optional: when the header
/// does not contain it, it is ignored, which tolerates small format variations.
struct ImportProfile {
    std::string name;      // identifier used on the command line, e.g. "sparkasse"
    std::string label;     // human-readable description
    bool verified = false; // checked against a real export
    bool builtin = false;

    char delimiter = ';';
    char quote = '"'; // '\0' = no quoting
    Encoding encoding = Encoding::Auto;
    std::string date_format = "%d.%m.%Y";
    NumberFormat numbers = kGermanNumbers;

    std::string booking_date;
    std::string value_date;
    std::string amount; // signed amount
    std::string debit;  // alternative to `amount`: money out (sign ignored)
    std::string credit; // alternative to `amount`: money in
    std::string payee;
    std::string payee_incoming; // if set and the amount is positive, the payee comes from here
    std::string purpose;
    std::string counterparty_iban;
    std::string own_iban; // the exported account's IBAN on every row
    std::string bank_category;
    std::string booking_text;
    std::string status;         // e.g. "booked" / "pending" column
    std::string pending_marker; // rows whose status contains this text are skipped
};

/// The presets shipped with the program.
std::span<const ImportProfile> builtin_profiles();
const ImportProfile* find_builtin_profile(std::string_view name);

/// Returns an error message if the profile cannot work (e.g. no date column), else empty.
std::string validate_profile(const ImportProfile& profile);

} // namespace finance::core
