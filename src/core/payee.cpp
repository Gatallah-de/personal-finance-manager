#include <finance/core/payee.hpp>
#include <finance/core/text.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

namespace finance::core {

namespace {

std::vector<std::string> split_words(std::string_view text) {
    std::vector<std::string> words;
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t end = std::min(text.find(' ', i), text.size());
        if (end > i) {
            words.emplace_back(text.substr(i, end - i));
        }
        i = end + 1;
    }
    return words;
}

// Folded word without the punctuation legal forms are written with: "S.a.r.l." -> "sarl",
// "Co.," -> "co", "(haftungsbeschränkt)" -> "haftungsbeschränkt".
std::string key(std::string_view word) {
    std::string result;
    for (const char c : fold_case(word)) {
        if (c != '.' && c != ',' && c != '(' && c != ')') {
            result += c;
        }
    }
    return result;
}

bool is_connector(std::string_view k) {
    return k == "&" || k == "+" || k == "u" || k == "und";
}

bool is_digits(std::string_view word) {
    return !word.empty() && std::all_of(word.begin(), word.end(), [](char c) {
        return (c >= '0' && c <= '9') || c == '.' || c == ',';
    });
}

// Legal forms as sequences of keys; "&" stands for any connector (&, +, u., und).
const std::vector<std::vector<std::string_view>>& legal_forms() {
    static const std::vector<std::vector<std::string_view>> forms = {
        {"gmbh", "&", "co", "kg"},
        {"gmbh", "&", "co", "kgaa"},
        {"gmbh", "&", "co", "ohg"},
        {"ag", "&", "co", "kg"},
        {"ag", "&", "co", "ohg"},
        {"se", "&", "co", "kg"},
        {"se", "&", "co", "kgaa"},
        {"ug", "&", "co", "kg"},
        {"gmbh", "&", "cokg"},
        {"ug", "haftungsbeschr\xC3\xA4nkt"},
        {"et", "cie"},
        {"s\xC3\xA0", "rl"}, // S.à r.l.
        {"sa", "rl"},        // S.A R.L.
        {"gmbh"},
        {"mbh"},
        {"ag"},
        {"kg"},
        {"kgaa"},
        {"ohg"},
        {"gbr"},
        {"ug"},
        {"se"},
        {"ek"},
        {"ev"},
        {"sarl"},
        {"s\xC3\xA0rl"},
        {"sca"},
        {"sa"},
        {"sas"},
        {"spa"},
        {"srl"},
        {"bv"},
        {"nv"},
        {"ab"},
        {"as"},
        {"oy"},
        {"ltd"},
        {"limited"},
        {"plc"},
        {"llc"},
        {"inc"},
        {"corp"},
    };
    return forms;
}

// Length of the legal form ending the words, or 0. Never consumes every word.
std::size_t legal_suffix_length(const std::vector<std::string>& words) {
    for (const auto& form : legal_forms()) {
        if (form.size() >= words.size()) {
            continue;
        }
        const std::size_t start = words.size() - form.size();
        bool match = true;
        for (std::size_t k = 0; k < form.size() && match; ++k) {
            const std::string word = key(words[start + k]);
            match = form[k] == "&" ? is_connector(word) : word == form[k];
        }
        if (match) {
            return form.size();
        }
    }
    return 0;
}

// Removes "sagt (vielen) Dank(e) [number]" at the end, as card terminals write it.
void strip_thanks(std::vector<std::string>& words) {
    for (std::size_t i = 1; i < words.size(); ++i) {
        if (key(words[i]) != "sagt") {
            continue;
        }
        std::size_t j = i + 1;
        if (j < words.size() && key(words[j]) == "vielen") {
            ++j;
        }
        if (j >= words.size() || (key(words[j]) != "dank" && key(words[j]) != "danke")) {
            continue;
        }
        ++j;
        while (j < words.size() && is_digits(words[j])) {
            ++j;
        }
        if (j == words.size()) {
            words.resize(i);
            return;
        }
    }
}

void strip_trailing_punctuation(std::vector<std::string>& words) {
    while (!words.empty()) {
        auto& last = words.back();
        while (!last.empty() && (last.back() == ',' || last.back() == '-' || last.back() == '/')) {
            last.pop_back();
        }
        if (!last.empty()) {
            return;
        }
        words.pop_back();
    }
}

} // namespace

std::string display_payee(std::string_view payee) {
    const std::string normalized = normalize_spaces(payee);
    if (find_folded(normalized, "paypal") != std::string_view::npos) {
        return "PayPal";
    }

    auto words = split_words(normalized);
    strip_thanks(words);
    strip_trailing_punctuation(words);
    while (const std::size_t length = legal_suffix_length(words)) {
        words.resize(words.size() - length);
        strip_trailing_punctuation(words);
    }
    if (words.empty()) {
        return normalized;
    }

    std::string result;
    for (const auto& word : words) {
        if (!result.empty()) {
            result += ' ';
        }
        result += word;
    }
    return result;
}

} // namespace finance::core
