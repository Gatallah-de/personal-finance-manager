#pragma once

#include <finance/core/date.hpp>
#include <finance/core/import_profile.hpp>
#include <finance/core/money.hpp>

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace finance::core {

/// One row of a bank export, mapped through an ImportProfile. Text is UTF-8.
struct StatementRow {
    std::size_t line = 0;
    Date booking_date{};
    std::optional<Date> value_date;
    Money amount;
    std::string payee;
    std::string purpose;
    std::string counterparty_iban;
    std::string own_iban;
    std::string bank_category;
    std::string booking_text;
    bool pending = false;
};

struct RowError {
    std::size_t line = 0;
    std::string message;
};

struct ParsedStatement {
    std::size_t header_line = 0;
    std::vector<StatementRow> rows;
    std::vector<RowError> errors; // rows that could not be read
};

/// The file does not match the profile at all (e.g. no header row found).
class StatementFormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Parses UTF-8 text with the profile. Rows with errors are reported in `errors` and left
/// out of `rows`. Throws StatementFormatError if no matching header row exists.
ParsedStatement parse_statement(std::string_view text, const ImportProfile& profile);

/// How well the text matches the profile: the number of the profile's columns found in the
/// header row, or 0 if the header is missing or a required column is absent.
int profile_match_score(std::string_view text, const ImportProfile& profile);

/// Stable identity of a row for duplicate detection: a hash of date, amount, payee and
/// purpose (case and spacing normalised), plus `occurrence`, which numbers otherwise
/// identical rows within one file (two coffees for the same price on the same day).
std::string transaction_fingerprint(const StatementRow& row, std::size_t occurrence);

/// For PayPal payments ("PayPal Europe ..." as payee), the merchant named in the purpose
/// text ("... Ihr Einkauf bei Spotify AB"), if present.
std::optional<std::string> paypal_merchant(std::string_view payee, std::string_view purpose);

} // namespace finance::core
