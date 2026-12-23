#pragma once

#include <finance/core/rules.hpp>
#include <finance/storage/database.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace finance::storage {

class RuleRepository {
public:
    explicit RuleRepository(Database& db) : db_(db) {}

    /// Inserts and returns the new id (the `id` field of the argument is ignored).
    core::Id insert(const core::Rule& rule);
    void update(const core::Rule& rule);
    void remove(core::Id id);
    [[nodiscard]] std::optional<core::Rule> find(core::Id id);
    /// In evaluation order: priority, then id.
    [[nodiscard]] std::vector<core::Rule> list();
    /// Number of transactions currently categorised by each rule (unused rules omitted).
    [[nodiscard]] std::map<core::Id, std::int64_t> usage_counts();

private:
    Database& db_;
};

} // namespace finance::storage
