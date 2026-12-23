#include <finance/core/text.hpp>
#include <finance/core/types.hpp>

namespace finance::core {

std::string_view to_string(CategoryKind kind) noexcept {
    switch (kind) {
    case CategoryKind::Expense:
        return "expense";
    case CategoryKind::Income:
        return "income";
    case CategoryKind::Transfer:
        return "transfer";
    }
    return "expense";
}

std::optional<CategoryKind> parse_category_kind(std::string_view text) {
    const std::string lower = to_lower_ascii(trim(text));
    if (lower == "expense") {
        return CategoryKind::Expense;
    }
    if (lower == "income") {
        return CategoryKind::Income;
    }
    if (lower == "transfer") {
        return CategoryKind::Transfer;
    }
    return std::nullopt;
}

std::string_view to_string(CategorySource source) noexcept {
    switch (source) {
    case CategorySource::None:
        return "none";
    case CategorySource::Rule:
        return "rule";
    case CategorySource::Manual:
        return "manual";
    case CategorySource::Import:
        return "import";
    }
    return "none";
}

std::optional<CategorySource> parse_category_source(std::string_view text) {
    if (text == "none") {
        return CategorySource::None;
    }
    if (text == "rule") {
        return CategorySource::Rule;
    }
    if (text == "manual") {
        return CategorySource::Manual;
    }
    if (text == "import") {
        return CategorySource::Import;
    }
    return std::nullopt;
}

} // namespace finance::core
