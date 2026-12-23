#include <finance/core/csv_writer.hpp>

namespace finance::core {

std::string csv_field(std::string_view value, char delimiter) {
    const bool needs_quotes =
        value.find_first_of(std::string{delimiter, '"', '\r', '\n'}) != std::string_view::npos ||
        (!value.empty() && (value.front() == ' ' || value.back() == ' '));
    if (!needs_quotes) {
        return std::string(value);
    }
    std::string out;
    out.reserve(value.size() + 2);
    out += '"';
    for (const char c : value) {
        if (c == '"') {
            out += '"';
        }
        out += c;
    }
    out += '"';
    return out;
}

void write_csv_row(std::ostream& out, const std::vector<std::string>& fields, char delimiter) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i > 0) {
            out << delimiter;
        }
        out << csv_field(fields[i], delimiter);
    }
    out << '\n';
}

} // namespace finance::core
