#pragma once

#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::storage {

/// All set fields must match. Results are ordered newest first.
struct TransactionFilter {
    std::optional<core::Id> account_id;
    std::optional<core::Id> category_id;
    bool uncategorized_only = false;
    std::optional<core::Date> from; // inclusive
    std::optional<core::Date> to;   // inclusive
    std::optional<core::Money> min_amount;
    std::optional<core::Money> max_amount;
    std::string search;    // full-text search over payee, purpose and notes
    std::size_t limit = 0; // 0 = no limit
};

class TransactionRepository {
public:
    explicit TransactionRepository(Database& db) : db_(db) {}

    /// Inserts and returns the new id (the `id` field of the argument is ignored).
    core::Id insert(const core::Transaction& transaction);
    /// Overwrites all fields of the transaction with the given id.
    void update(const core::Transaction& transaction);
    /// Changes only the category fields. Unlike update(), this does not touch `updated_at`:
    /// automatic re-categorisation is not a user edit.
    void set_category(core::Id id, std::optional<core::Id> category_id, core::CategorySource source,
                      std::optional<core::Id> rule_id);
    void remove(core::Id id);

    [[nodiscard]] std::optional<core::Transaction> find(core::Id id);
    [[nodiscard]] std::vector<core::Transaction> query(const TransactionFilter& filter);

private:
    Database& db_;
};

/// Turns free text into a safe FTS5 query: every word must match as a prefix, and FTS5
/// syntax characters (quotes, operators) are treated literally. "rewe mark" ->
/// "\"rewe\"* \"mark\"*". Returns an empty string for blank input.
std::string to_fts5_query(std::string_view text);

} // namespace finance::storage
