#pragma once

#include <ostream>
#include <string>
#include <vector>

namespace finance::cli {

enum class Align { Left, Right };

struct Column {
    std::string header;
    Align align = Align::Left;
};

/// A plain-text table with aligned columns; widths are measured in UTF-8 code points.
class Table {
public:
    explicit Table(std::vector<Column> columns) : columns_(std::move(columns)) {}

    void add_row(std::vector<std::string> cells);
    void print(std::ostream& out) const;
    [[nodiscard]] bool empty() const noexcept { return rows_.empty(); }

private:
    std::vector<Column> columns_;
    std::vector<std::vector<std::string>> rows_;
};

} // namespace finance::cli
