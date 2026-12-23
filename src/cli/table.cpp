#include "table.hpp"

#include <finance/core/text.hpp>

#include <algorithm>

namespace finance::cli {

void Table::add_row(std::vector<std::string> cells) {
    cells.resize(columns_.size());
    rows_.push_back(std::move(cells));
}

void Table::print(std::ostream& out) const {
    std::vector<std::size_t> widths;
    for (const auto& column : columns_) {
        widths.push_back(core::utf8_width(column.header));
    }
    for (const auto& row : rows_) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            widths[i] = std::max(widths[i], core::utf8_width(row[i]));
        }
    }

    const auto print_row = [&](const std::vector<std::string>& cells) {
        std::string line;
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const std::string padding(widths[i] - core::utf8_width(cells[i]), ' ');
            if (i > 0) {
                line += "  ";
            }
            line += columns_[i].align == Align::Right ? padding + cells[i] : cells[i] + padding;
        }
        // No trailing spaces at the end of a line.
        line.erase(line.find_last_not_of(' ') + 1);
        out << line << '\n';
    };

    std::vector<std::string> headers;
    std::vector<std::string> rules;
    for (std::size_t i = 0; i < columns_.size(); ++i) {
        headers.push_back(columns_[i].header);
        rules.emplace_back(widths[i], '-');
    }
    print_row(headers);
    print_row(rules);
    for (const auto& row : rows_) {
        print_row(row);
    }
}

} // namespace finance::cli
