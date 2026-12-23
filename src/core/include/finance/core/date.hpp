#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace finance::core {

using Date = std::chrono::year_month_day;

/// Parses a strict ISO date "YYYY-MM-DD"; rejects impossible dates such as 2026-02-30.
std::optional<Date> parse_iso_date(std::string_view text);

/// Formats as "YYYY-MM-DD".
std::string format_iso_date(Date date);

/// Today's date in the local time zone.
Date today();

} // namespace finance::core
