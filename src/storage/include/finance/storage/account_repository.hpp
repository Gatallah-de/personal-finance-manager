#pragma once

#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <optional>
#include <string_view>
#include <vector>

namespace finance::storage {

struct AccountStats {
    core::Id account_id = 0;
    std::int64_t transaction_count = 0;
    core::Money balance;
};

class AccountRepository {
public:
    explicit AccountRepository(Database& db) : db_(db) {}

    /// Inserts and returns the new id. Throws ConstraintError if the name exists.
    core::Id insert(const core::Account& account);
    void remove(core::Id id);

    [[nodiscard]] std::vector<core::Account> list();
    [[nodiscard]] std::optional<core::Account> find(core::Id id);
    /// Case-insensitive lookup.
    [[nodiscard]] std::optional<core::Account> find_by_name(std::string_view name);
    /// Lookup by normalised IBAN.
    [[nodiscard]] std::optional<core::Account> find_by_iban(std::string_view iban);

    /// Transaction count and balance per account (accounts without transactions included).
    [[nodiscard]] std::vector<AccountStats> stats();

private:
    Database& db_;
};

} // namespace finance::storage
