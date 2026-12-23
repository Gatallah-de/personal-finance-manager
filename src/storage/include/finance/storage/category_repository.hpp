#pragma once

#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace finance::storage {

class CategoryRepository {
public:
    explicit CategoryRepository(Database& db) : db_(db) {}

    /// Inserts and returns the new id. Throws ConstraintError if the name exists.
    core::Id insert(const core::Category& category);
    /// Deletes the category; its transactions become uncategorised.
    void remove(core::Id id);

    [[nodiscard]] std::vector<core::Category> list();
    [[nodiscard]] std::optional<core::Category> find(core::Id id);
    /// Case-insensitive lookup.
    [[nodiscard]] std::optional<core::Category> find_by_name(std::string_view name);

    /// Number of transactions per category id (categories without transactions omitted).
    [[nodiscard]] std::map<core::Id, std::int64_t> transaction_counts();

private:
    Database& db_;
};

} // namespace finance::storage
