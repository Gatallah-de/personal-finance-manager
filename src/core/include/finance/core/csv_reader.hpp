#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace finance::core {

struct CsvRecord {
    std::size_t line = 0; // 1-based line where the record starts
    std::vector<std::string> fields;
};

class CsvError : public std::runtime_error {
public:
    CsvError(const std::string& message, std::size_t line)
        : std::runtime_error("line " + std::to_string(line) + ": " + message), line_(line) {}
    [[nodiscard]] std::size_t line() const noexcept { return line_; }

private:
    std::size_t line_;
};

/// Parses delimited text (RFC 4180, leniently): fields may be quoted with `quote`, quotes
/// inside quoted fields are doubled, quoted fields may contain delimiters and line breaks.
/// A quote inside an unquoted field is an ordinary character. Accepts \n, \r\n and \r line
/// endings and skips blank lines. `quote == '\0'` disables quoting. Throws CsvError for an
/// unterminated quoted field.
std::vector<CsvRecord> parse_csv(std::string_view text, char delimiter, char quote = '"');

} // namespace finance::core
