#pragma once

#include <finance/core/import_profile.hpp>
#include <finance/core/statement.hpp>
#include <finance/core/types.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/import_repository.hpp>

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace finance::app {

struct ImportOptions {
    std::string profile; // empty: detect from the file's header
    std::string account; // empty: the account whose IBAN the file names, or the only account
    bool dry_run = false;
};

enum class RowOutcome { Imported, Duplicate, Pending, ZeroAmount };

struct ImportRowResult {
    core::StatementRow row; // as read from the file
    RowOutcome outcome = RowOutcome::Imported;
    std::string payee; // after enrichment (e.g. the merchant behind a PayPal payment)
    std::optional<core::Id> category_id;
    core::CategorySource category_source = core::CategorySource::None;
    bool transfer = false; // between the user's own accounts
};

struct ImportReport {
    core::ImportProfile profile;
    core::Account account;
    std::string file_name;
    bool dry_run = false;

    std::size_t rows = 0;       // data rows in the file
    std::size_t imported = 0;   // new transactions
    std::size_t duplicates = 0; // already in the database
    std::size_t pending = 0;    // not yet booked by the bank; skipped
    std::size_t zero = 0;       // amount 0.00 (e.g. empty statement-of-account rows); skipped

    // Among the imported rows:
    std::size_t by_bank_category = 0;
    std::size_t transfers = 0;
    std::size_t uncategorized = 0;
    std::map<std::string, std::size_t> unmapped_bank_categories; // name -> imported rows

    std::optional<core::Id> batch_id; // set if anything was imported (and not a dry run)
    std::optional<storage::ImportBatch> previous_import; // the same file was imported before
    std::vector<ImportRowResult> results;                // one per data row, in file order
};

struct UndoResult {
    storage::ImportBatch batch;
    std::int64_t removed = 0; // transactions deleted
    std::int64_t edited = 0;  // of those, changed by the user after import
};

/// Imports bank CSV exports. One import is one database transaction: either every new row
/// is stored (as one batch that can be undone) or none is.
///
/// Pipeline per row: skip pending and zero-amount rows -> fingerprint (duplicates are
/// skipped) -> payee enrichment (PayPal merchant) -> category: transfer between own accounts
/// (own IBANs or the `own_names` setting), else the bank's category via the mapping table,
/// else none. Rows are never categorised from a different account's mapping.
class ImportService {
public:
    explicit ImportService(storage::Database& db);

    ImportReport import_file(const std::filesystem::path& file, const ImportOptions& options);
    ImportReport import_bytes(std::string_view bytes, const std::string& file_name,
                              const ImportOptions& options);

    [[nodiscard]] std::vector<storage::ImportBatch> batches();
    /// Deletes an import batch and its transactions; the most recent one by default.
    UndoResult undo(std::optional<core::Id> batch_id);

    // Profiles: the built-in presets followed by user-defined ones.
    [[nodiscard]] std::vector<core::ImportProfile> profiles();
    [[nodiscard]] core::ImportProfile profile(std::string_view name);
    void add_profile(const core::ImportProfile& profile);
    void remove_profile(std::string_view name);
    /// The profile whose columns best match the file. Throws UserError if none or ambiguous.
    [[nodiscard]] core::ImportProfile detect_profile(std::string_view bytes);

    // Bank categories
    [[nodiscard]] std::vector<storage::BankCategoryMapping> bank_category_mappings();
    /// Maps a bank category onto one of ours and re-categorises already imported rows that
    /// were not categorised by a rule or by hand. Returns how many rows changed.
    std::int64_t map_bank_category(std::string_view profile, std::string_view bank_category,
                                   std::string_view category);
    /// Leaves rows with this bank category uncategorised from now on.
    std::int64_t ignore_bank_category(std::string_view profile, std::string_view bank_category);

private:
    core::Account resolve_account(const std::string& name, const std::string& file_iban);

    storage::Database& db_;
};

} // namespace finance::app
