#pragma once

#include <finance/core/import_profile.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::storage {

struct ImportBatch {
    core::Id id = 0;
    core::Id account_id = 0;
    std::string profile;
    std::string file_name;
    std::string file_sha256;
    std::string imported_at; // UTC, ISO 8601
    std::int64_t rows_total = 0;
    std::int64_t rows_imported = 0;
    std::int64_t rows_duplicate = 0;
};

struct BankCategoryMapping {
    std::string profile;
    std::string name;
    std::optional<core::Id> category_id;
    bool ignored = false;
    [[nodiscard]] bool unmapped() const noexcept { return !category_id && !ignored; }
};

/// Import profiles, import batches and bank category mappings.
class ImportRepository {
public:
    explicit ImportRepository(Database& db) : db_(db) {}

    // User-defined profiles
    void insert_profile(const core::ImportProfile& profile);
    void remove_profile(std::string_view name);
    [[nodiscard]] std::optional<core::ImportProfile> find_profile(std::string_view name);
    [[nodiscard]] std::vector<core::ImportProfile> list_profiles();

    // Batches
    core::Id insert_batch(const ImportBatch& batch);
    void update_batch_counts(core::Id id, std::int64_t total, std::int64_t imported,
                             std::int64_t duplicate);
    /// Deletes the batch and, by cascade, its transactions.
    void remove_batch(core::Id id);
    [[nodiscard]] std::optional<ImportBatch> find_batch(core::Id id);
    [[nodiscard]] std::vector<ImportBatch> list_batches(); // newest first
    [[nodiscard]] std::optional<ImportBatch> find_batch_by_file(core::Id account_id,
                                                                std::string_view sha256);
    [[nodiscard]] std::int64_t count_in_batch(core::Id id);
    /// Transactions of the batch that were changed after import.
    [[nodiscard]] std::int64_t count_edited_in_batch(core::Id id);

    [[nodiscard]] bool fingerprint_exists(core::Id account_id, std::string_view fingerprint);

    // Bank categories
    /// Mappings of one profile, keyed by core::fold_case(name).
    [[nodiscard]] std::map<std::string, BankCategoryMapping> mappings(std::string_view profile);
    [[nodiscard]] std::vector<BankCategoryMapping> list_mappings();
    /// Records a bank category name as seen (unmapped) unless it is already known.
    void register_bank_category(std::string_view profile, std::string_view name);
    void set_mapping(const BankCategoryMapping& mapping);
    /// Re-applies a mapping to imported transactions of that profile and bank category whose
    /// category did not come from a rule or the user. Returns the number changed.
    std::int64_t apply_mapping(const BankCategoryMapping& mapping);

private:
    Database& db_;
};

} // namespace finance::storage
