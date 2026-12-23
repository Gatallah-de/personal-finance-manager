#pragma once

#include <finance/core/date.hpp>
#include <finance/core/money.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace finance::core {

using Id = std::int64_t;

enum class CategoryKind { Expense, Income, Transfer };

/// How a transaction got its category. Precedence when categorising automatically:
/// Manual (never overwritten) > Rule > Import (the bank's own category, mapped) > None.
enum class CategorySource { None, Rule, Manual, Import };

std::string_view to_string(CategoryKind kind) noexcept;
std::optional<CategoryKind> parse_category_kind(std::string_view text);

std::string_view to_string(CategorySource source) noexcept;
std::optional<CategorySource> parse_category_source(std::string_view text);

struct Account {
    Id id = 0;
    std::string name;
    std::string iban; // normalised, may be empty
    std::string currency = "EUR";
};

struct Category {
    Id id = 0;
    std::string name;
    CategoryKind kind = CategoryKind::Expense;
    std::optional<Id> parent_id;
};

struct Transaction {
    Id id = 0;
    Id account_id = 0;
    Date booking_date{};
    std::optional<Date> value_date;
    Money amount; // negative = money out
    std::string payee;
    std::string purpose;
    std::string counterparty_iban;
    std::string notes;
    std::optional<Id> category_id;
    CategorySource category_source = CategorySource::None;
    std::string bank_category; // the bank's own category text, kept for re-mapping
    std::string booking_text;  // e.g. "KARTENZAHLUNG", "GUTSCHR. UEBERWEISUNG"
    std::optional<Id> import_batch_id;
    std::optional<Id> rule_id; // the rule that set the category (source Rule); none = built-in
    std::optional<std::string> fingerprint; // set for imported rows (duplicate detection)
};

} // namespace finance::core
