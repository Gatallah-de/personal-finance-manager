#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace finance::test {

inline std::filesystem::path fixture_path(const std::string& name) {
    return std::filesystem::path(FINANCE_FIXTURE_DIR) / "csv" / name;
}

/// The raw bytes of a fixture file (no newline or encoding conversion).
inline std::string read_fixture(const std::string& name) {
    std::ifstream in(fixture_path(name), std::ios::binary);
    if (!in) {
        throw std::runtime_error("missing fixture " + name);
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

} // namespace finance::test
