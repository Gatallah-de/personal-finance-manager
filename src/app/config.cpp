#include <finance/app/config.hpp>
#include <finance/app/errors.hpp>
#include <finance/core/text.hpp>

#include <algorithm>
#include <array>

namespace finance::app {

namespace {

constexpr std::array<SettingInfo, 1> kSettings = {{
    {"own_names", "Your name as it appears as payee on transfers between your own accounts "
                  "(several separated by ';'). Such transfers are categorised as transfers."},
}};

std::string canonical_key(std::string_view key) {
    std::string result = core::to_lower_ascii(core::trim(key));
    std::replace(result.begin(), result.end(), '-', '_');
    const bool known = std::any_of(kSettings.begin(), kSettings.end(),
                                   [&](const SettingInfo& s) { return s.key == result; });
    if (!known) {
        std::string names;
        for (const auto& s : kSettings) {
            names += (names.empty() ? "" : ", ") + std::string(s.key);
        }
        throw UserError("unknown setting '" + std::string(key) + "'; known settings: " + names);
    }
    return result;
}

} // namespace

std::span<const SettingInfo> known_settings() noexcept {
    return kSettings;
}

std::optional<std::string> Config::get(std::string_view key) {
    return settings_.get(canonical_key(key));
}

void Config::set(std::string_view key, std::string_view value) {
    settings_.set(canonical_key(key), core::trim(value));
}

void Config::unset(std::string_view key) {
    settings_.remove(canonical_key(key));
}

std::map<std::string, std::string> Config::all() {
    return settings_.all();
}

std::vector<std::string> Config::own_names() {
    std::vector<std::string> names;
    const std::string value = settings_.get("own_names").value_or("");
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t end = std::min(value.find(';', start), value.size());
        if (const auto name = core::trim(std::string_view(value).substr(start, end - start));
            !name.empty()) {
            names.emplace_back(name);
        }
        start = end + 1;
    }
    return names;
}

} // namespace finance::app
