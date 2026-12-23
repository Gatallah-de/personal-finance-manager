#include <finance/core/csv_reader.hpp>
#include <finance/core/iban.hpp>
#include <finance/core/sha256.hpp>
#include <finance/core/statement.hpp>
#include <finance/core/text.hpp>

#include <algorithm>

namespace finance::core {

namespace {

// Exports put a few metadata lines before the header; look this far for it.
constexpr std::size_t kHeaderSearchLimit = 30;

struct Columns {
    std::optional<std::size_t> booking_date, value_date, amount, debit, credit, payee,
        payee_incoming, purpose, counterparty_iban, own_iban, bank_category, booking_text, status;

    [[nodiscard]] bool has_required() const {
        return booking_date && (amount || (debit && credit)) &&
               (payee || payee_incoming || purpose);
    }
    [[nodiscard]] int count() const {
        int n = 0;
        for (const auto& c :
             {booking_date, value_date, amount, debit, credit, payee, payee_incoming, purpose,
              counterparty_iban, own_iban, bank_category, booking_text, status}) {
            n += c ? 1 : 0;
        }
        return n;
    }
};

std::string header_key(std::string_view text) {
    return fold_case(normalize_spaces(text));
}

std::optional<std::size_t> find_column(const std::vector<std::string>& header,
                                       const std::string& name) {
    if (name.empty()) {
        return std::nullopt;
    }
    const std::string key = header_key(name);
    for (std::size_t i = 0; i < header.size(); ++i) {
        if (header_key(header[i]) == key) {
            return i;
        }
    }
    return std::nullopt;
}

Columns map_columns(const std::vector<std::string>& header, const ImportProfile& p) {
    Columns c;
    c.booking_date = find_column(header, p.booking_date);
    c.value_date = find_column(header, p.value_date);
    c.amount = find_column(header, p.amount);
    c.debit = find_column(header, p.debit);
    c.credit = find_column(header, p.credit);
    c.payee = find_column(header, p.payee);
    c.payee_incoming = find_column(header, p.payee_incoming);
    c.purpose = find_column(header, p.purpose);
    c.counterparty_iban = find_column(header, p.counterparty_iban);
    c.own_iban = find_column(header, p.own_iban);
    c.bank_category = find_column(header, p.bank_category);
    c.booking_text = find_column(header, p.booking_text);
    c.status = p.pending_marker.empty() ? std::nullopt : find_column(header, p.status);
    return c;
}

struct Located {
    std::vector<CsvRecord> records;
    std::size_t header_index = 0;
    Columns columns;
};

std::optional<Located> locate_header(std::string_view text, const ImportProfile& profile) {
    Located located;
    located.records = parse_csv(text, profile.delimiter, profile.quote);
    const std::size_t limit = std::min(located.records.size(), kHeaderSearchLimit);
    for (std::size_t i = 0; i < limit; ++i) {
        const Columns columns = map_columns(located.records[i].fields, profile);
        if (columns.has_required()) {
            located.header_index = i;
            located.columns = columns;
            return located;
        }
    }
    return std::nullopt;
}

std::optional<Money> parse_unsigned(std::string_view text, NumberFormat numbers) {
    auto value = parse_money(text, numbers);
    if (value && value->is_negative()) {
        value = -*value;
    }
    return value;
}

} // namespace

int profile_match_score(std::string_view text, const ImportProfile& profile) {
    try {
        const auto located = locate_header(text, profile);
        return located ? located->columns.count() : 0;
    } catch (const CsvError&) {
        return 0;
    }
}

ParsedStatement parse_statement(std::string_view text, const ImportProfile& profile) {
    std::optional<Located> located;
    try {
        located = locate_header(text, profile);
    } catch (const CsvError& e) {
        throw StatementFormatError(e.what());
    }
    if (!located) {
        throw StatementFormatError("no header row with the columns of profile '" + profile.name +
                                   "' found (expected e.g. '" + profile.booking_date + "')");
    }

    const Columns& col = located->columns;
    const std::size_t header_size = located->records[located->header_index].fields.size();
    ParsedStatement result;
    result.header_line = located->records[located->header_index].line;

    for (std::size_t r = located->header_index + 1; r < located->records.size(); ++r) {
        const CsvRecord& record = located->records[r];
        const auto& fields = record.fields;
        if (std::all_of(fields.begin(), fields.end(),
                        [](const std::string& f) { return trim(f).empty(); })) {
            continue;
        }
        const auto error = [&](std::string message) {
            result.errors.push_back({record.line, std::move(message)});
        };
        // Extra trailing fields are tolerated only when empty (e.g. a trailing delimiter).
        if (fields.size() > header_size &&
            std::any_of(fields.begin() + static_cast<std::ptrdiff_t>(header_size), fields.end(),
                        [](const std::string& f) { return !trim(f).empty(); })) {
            error("more fields than the header has (" + std::to_string(fields.size()) + " vs " +
                  std::to_string(header_size) + ")");
            continue;
        }
        // Missing trailing fields count as empty.
        const auto field = [&](const std::optional<std::size_t>& index) -> std::string {
            if (!index || *index >= fields.size()) {
                return {};
            }
            return std::string(trim(fields[*index]));
        };

        StatementRow row;
        row.line = record.line;

        const std::string date_text = field(col.booking_date);
        const auto date = parse_date(date_text, profile.date_format);
        if (!date) {
            error("invalid booking date '" + date_text + "' (expected " + profile.date_format +
                  ")");
            continue;
        }
        row.booking_date = *date;

        if (const std::string value_text = field(col.value_date); !value_text.empty()) {
            row.value_date = parse_date(value_text, profile.date_format);
            if (!row.value_date) {
                error("invalid value date '" + value_text + "'");
                continue;
            }
        }

        if (col.amount) {
            const std::string amount_text = field(col.amount);
            const auto amount = parse_money(amount_text, profile.numbers);
            if (!amount) {
                error("invalid amount '" + amount_text + "'");
                continue;
            }
            row.amount = *amount;
        } else {
            const std::string debit_text = field(col.debit);
            const std::string credit_text = field(col.credit);
            const auto debit = debit_text.empty() ? std::optional<Money>(Money{})
                                                  : parse_unsigned(debit_text, profile.numbers);
            const auto credit = credit_text.empty() ? std::optional<Money>(Money{})
                                                    : parse_unsigned(credit_text, profile.numbers);
            if (!debit || !credit || (debit_text.empty() && credit_text.empty())) {
                error("invalid debit/credit amount '" + debit_text + "' / '" + credit_text + "'");
                continue;
            }
            row.amount = *credit - *debit;
        }

        row.payee = field(col.payee);
        if (col.payee_incoming && (row.amount > Money{} || row.payee.empty())) {
            if (std::string incoming = field(col.payee_incoming); !incoming.empty()) {
                row.payee = std::move(incoming);
            }
        }
        row.purpose = field(col.purpose);
        row.counterparty_iban = normalize_iban(field(col.counterparty_iban));
        row.own_iban = normalize_iban(field(col.own_iban));
        row.bank_category = field(col.bank_category);
        row.booking_text = field(col.booking_text);
        row.pending = col.status &&
                      find_folded(field(col.status), profile.pending_marker) != std::string::npos;
        result.rows.push_back(std::move(row));
    }
    return result;
}

std::string transaction_fingerprint(const StatementRow& row, std::size_t occurrence) {
    const std::string canonical =
        format_iso_date(row.booking_date) + '|' + std::to_string(row.amount.cents()) + '|' +
        fold_case(normalize_spaces(row.payee)) + '|' + fold_case(normalize_spaces(row.purpose)) +
        '|' + std::to_string(occurrence);
    return sha256_hex(canonical).substr(0, 32);
}

std::optional<std::string> paypal_merchant(std::string_view payee, std::string_view purpose) {
    if (find_folded(payee, "paypal") == std::string_view::npos) {
        return std::nullopt;
    }
    constexpr std::string_view kMarker = "ihr einkauf bei ";
    const std::size_t pos = find_folded(purpose, kMarker);
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view merchant = trim(purpose.substr(pos + kMarker.size()));
    while (!merchant.empty() &&
           (merchant.back() == '.' || merchant.back() == ',' || merchant.back() == ';')) {
        merchant.remove_suffix(1);
    }
    std::string result = normalize_spaces(merchant);
    if (result.empty()) {
        return std::nullopt;
    }
    return result;
}

} // namespace finance::core
