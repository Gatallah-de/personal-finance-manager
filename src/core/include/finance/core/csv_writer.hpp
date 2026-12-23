#pragma once

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace finance::core {

/// Quotes a field per RFC 4180 when it contains the delimiter, a quote, a line break or
/// leading/trailing spaces; embedded quotes are doubled.
std::string csv_field(std::string_view value, char delimiter = ',');

/// Writes one CSV record terminated by "\n".
void write_csv_row(std::ostream& out, const std::vector<std::string>& fields, char delimiter = ',');

} // namespace finance::core
