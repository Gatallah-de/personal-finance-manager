#include <finance/core/rules.hpp>
#include <finance/core/text.hpp>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace finance::core {

namespace {

std::string fold_text(std::string_view text) {
    return fold_case(normalize_spaces(text));
}

// Lower-cases only the non-ASCII Latin-1 letters of a regular expression. ASCII case is
// handled by std::regex::icase; folding ASCII here would turn escapes such as \D or \S into
// \d or \s and change their meaning.
std::string fold_regex_pattern(std::string_view pattern) {
    std::string result(pattern);
    for (std::size_t i = 0; i + 1 < result.size(); ++i) {
        const auto lead = static_cast<unsigned char>(result[i]);
        const auto next = static_cast<unsigned char>(result[i + 1]);
        if (lead == 0xC3 && next >= 0x80 && next <= 0x9E && next != 0x97) {
            result[i + 1] = static_cast<char>(next + 0x20);
            ++i;
        }
    }
    return result;
}

// UTF-8 to wchar_t (UTF-16 on Windows, UTF-32 elsewhere). Invalid bytes become U+FFFD.
std::wstring widen(std::string_view text) {
    std::wstring result;
    result.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        char32_t code = 0xFFFD;
        if (lead < 0x80) {
            code = lead;
        } else if (lead >= 0xC2 && lead <= 0xF4) {
            length = lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            if (i + length <= text.size()) {
                code = lead & (0xFFu >> (length + 1));
                for (std::size_t k = 1; k < length; ++k) {
                    const auto next = static_cast<unsigned char>(text[i + k]);
                    if ((next & 0xC0) != 0x80) {
                        code = 0xFFFD;
                        length = k;
                        break;
                    }
                    code = (code << 6) | (next & 0x3Fu);
                }
            } else {
                length = 1;
            }
        }
        i += length;
        if constexpr (sizeof(wchar_t) == 2) {
            if (code > 0xFFFF) {
                code -= 0x10000;
                result.push_back(static_cast<wchar_t>(0xD800 + (code >> 10)));
                result.push_back(static_cast<wchar_t>(0xDC00 + (code & 0x3FF)));
                continue;
            }
        }
        result.push_back(static_cast<wchar_t>(code));
    }
    return result;
}

std::optional<std::wregex> compile(std::string_view pattern, std::string* error) {
    try {
        return std::wregex(widen(fold_regex_pattern(pattern)),
                           std::regex::ECMAScript | std::regex::icase | std::regex::optimize);
    } catch (const std::regex_error& e) {
        if (error != nullptr) {
            *error = std::string("invalid regular expression: ") + e.what();
        }
        return std::nullopt;
    }
}

} // namespace

std::string_view to_string(RuleField field) noexcept {
    switch (field) {
    case RuleField::Any:
        return "any";
    case RuleField::Payee:
        return "payee";
    case RuleField::Purpose:
        return "purpose";
    }
    return "any";
}

std::optional<RuleField> parse_rule_field(std::string_view text) {
    const std::string value = to_lower_ascii(trim(text));
    if (value == "any") {
        return RuleField::Any;
    }
    if (value == "payee") {
        return RuleField::Payee;
    }
    if (value == "purpose") {
        return RuleField::Purpose;
    }
    return std::nullopt;
}

std::string_view to_string(MatchType match) noexcept {
    switch (match) {
    case MatchType::Contains:
        return "contains";
    case MatchType::Equals:
        return "equals";
    case MatchType::Regex:
        return "regex";
    }
    return "contains";
}

std::optional<MatchType> parse_match_type(std::string_view text) {
    const std::string value = to_lower_ascii(trim(text));
    if (value == "contains") {
        return MatchType::Contains;
    }
    if (value == "equals") {
        return MatchType::Equals;
    }
    if (value == "regex") {
        return MatchType::Regex;
    }
    return std::nullopt;
}

std::string validate_rule(const Rule& rule) {
    if (trim(rule.pattern).empty()) {
        return "the pattern must not be empty";
    }
    if (rule.min_amount && rule.max_amount && *rule.min_amount > *rule.max_amount) {
        return "the minimum amount is larger than the maximum amount";
    }
    if (rule.match == MatchType::Regex) {
        std::string error;
        if (!compile(rule.pattern, &error)) {
            return error;
        }
    }
    return {};
}

CompiledRule::CompiledRule(Rule rule) : rule_(std::move(rule)) {
    if (const auto error = validate_rule(rule_); !error.empty()) {
        throw std::invalid_argument(error);
    }
    if (rule_.match == MatchType::Regex) {
        regex_ = compile(rule_.pattern, nullptr);
    } else {
        folded_pattern_ = fold_text(rule_.pattern);
    }
}

bool CompiledRule::matches_text(std::string_view text) const {
    const std::string folded = fold_text(text);
    switch (rule_.match) {
    case MatchType::Contains:
        return folded.find(folded_pattern_) != std::string::npos;
    case MatchType::Equals:
        return folded == folded_pattern_;
    case MatchType::Regex:
        return std::regex_search(widen(folded), *regex_);
    }
    return false;
}

bool CompiledRule::matches(const RuleSubject& subject) const {
    if (!rule_.enabled) {
        return false;
    }
    if (rule_.account_id && *rule_.account_id != subject.account_id) {
        return false;
    }
    if (rule_.min_amount && subject.amount < *rule_.min_amount) {
        return false;
    }
    if (rule_.max_amount && subject.amount > *rule_.max_amount) {
        return false;
    }
    switch (rule_.field) {
    case RuleField::Payee:
        return matches_text(subject.payee);
    case RuleField::Purpose:
        return matches_text(subject.purpose);
    case RuleField::Any:
        return matches_text(subject.payee) || matches_text(subject.purpose);
    }
    return false;
}

RuleSet::RuleSet(const std::vector<Rule>& rules) {
    std::vector<Rule> ordered;
    std::copy_if(rules.begin(), rules.end(), std::back_inserter(ordered),
                 [](const Rule& r) { return r.enabled; });
    std::stable_sort(ordered.begin(), ordered.end(), [](const Rule& a, const Rule& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
    });
    rules_.reserve(ordered.size());
    for (auto& rule : ordered) {
        rules_.emplace_back(std::move(rule));
    }
}

const Rule* RuleSet::first_match(const RuleSubject& subject) const {
    for (const auto& rule : rules_) {
        if (rule.matches(subject)) {
            return &rule.rule();
        }
    }
    return nullptr;
}

} // namespace finance::core
