#include <finance/core/csv_reader.hpp>

namespace finance::core {

std::vector<CsvRecord> parse_csv(std::string_view text, char delimiter, char quote) {
    std::vector<CsvRecord> records;
    CsvRecord record;
    std::string field;
    std::size_t line = 1;
    std::size_t i = 0;
    bool record_started = false;

    const auto end_field = [&] {
        record.fields.push_back(std::move(field));
        field.clear();
    };
    const auto end_record = [&] {
        end_field();
        const bool blank = record.fields.size() == 1 && record.fields.front().empty();
        if (!blank) {
            records.push_back(std::move(record));
        }
        record = CsvRecord{};
        record_started = false;
    };
    // Consumes one line break at position i (\n, \r\n or \r) and counts it.
    const auto consume_line_break = [&] {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            ++i;
        }
        ++i;
        ++line;
    };

    while (i < text.size()) {
        if (!record_started) {
            record.line = line;
            record_started = true;
        }
        const char c = text[i];

        if (quote != '\0' && c == quote && field.empty()) {
            // Quoted field: read until the closing quote (a doubled quote is a literal).
            const std::size_t start_line = line;
            ++i;
            bool closed = false;
            while (i < text.size()) {
                if (text[i] == quote) {
                    if (i + 1 < text.size() && text[i + 1] == quote) {
                        field += quote;
                        i += 2;
                        continue;
                    }
                    ++i;
                    closed = true;
                    break;
                }
                if (text[i] == '\n' || (text[i] == '\r')) {
                    field += '\n';
                    consume_line_break();
                    continue;
                }
                field += text[i++];
            }
            if (!closed) {
                throw CsvError("unterminated quoted field", start_line);
            }
            // Anything between the closing quote and the next delimiter is kept verbatim.
            while (i < text.size() && text[i] != delimiter && text[i] != '\n' && text[i] != '\r') {
                field += text[i++];
            }
            continue;
        }

        if (c == delimiter) {
            end_field();
            ++i;
        } else if (c == '\n' || c == '\r') {
            consume_line_break();
            end_record();
        } else {
            field += c;
            ++i;
        }
    }
    if (record_started) {
        end_record();
    }
    return records;
}

} // namespace finance::core
