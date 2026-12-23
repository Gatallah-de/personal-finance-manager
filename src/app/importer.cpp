#include <finance/app/config.hpp>
#include <finance/app/errors.hpp>
#include <finance/app/importer.hpp>
#include <finance/app/paths.hpp>
#include <finance/core/encoding.hpp>
#include <finance/core/sha256.hpp>
#include <finance/core/text.hpp>
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

namespace finance::app {

namespace {

constexpr std::size_t kMaxReportedErrors = 10;

std::string read_file(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw UserError("cannot open '" + path_to_utf8(file) + "'");
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string decode(std::string_view bytes, const core::ImportProfile& profile) {
    try {
        return core::decode_text(bytes, profile.encoding);
    } catch (const std::runtime_error& e) {
        throw UserError(e.what());
    }
}

std::string format_errors(const std::vector<core::RowError>& errors) {
    std::string message = std::to_string(errors.size()) + " row(s) could not be read, nothing "
                                                          "was imported:";
    for (std::size_t i = 0; i < errors.size() && i < kMaxReportedErrors; ++i) {
        message += "\n  line " + std::to_string(errors[i].line) + ": " + errors[i].message;
    }
    if (errors.size() > kMaxReportedErrors) {
        message += "\n  ... and " + std::to_string(errors.size() - kMaxReportedErrors) + " more";
    }
    return message;
}

bool is_own_name(std::string_view payee, const std::vector<std::string>& own_names) {
    const std::string key = core::fold_case(core::normalize_spaces(payee));
    return !key.empty() &&
           std::any_of(own_names.begin(), own_names.end(), [&](const std::string& name) {
               return core::fold_case(core::normalize_spaces(name)) == key;
           });
}

std::optional<core::Id> transfer_category(storage::CategoryRepository& categories) {
    std::optional<core::Id> fallback;
    for (const auto& c : categories.list()) {
        if (c.kind != core::CategoryKind::Transfer) {
            continue;
        }
        if (core::fold_case(c.name) == "transfer") {
            return c.id;
        }
        if (!fallback) {
            fallback = c.id;
        }
    }
    return fallback;
}

} // namespace

ImportService::ImportService(storage::Database& db) : db_(db) {}

// --- Import -----------------------------------------------------------------------------

ImportReport ImportService::import_file(const std::filesystem::path& file,
                                        const ImportOptions& options) {
    return import_bytes(read_file(file), path_to_utf8(file.filename()), options);
}

ImportReport ImportService::import_bytes(std::string_view bytes, const std::string& file_name,
                                         const ImportOptions& options) {
    ImportReport report;
    report.file_name = file_name;
    report.dry_run = options.dry_run;
    report.profile =
        core::trim(options.profile).empty() ? detect_profile(bytes) : profile(options.profile);

    const std::string text = decode(bytes, report.profile);
    core::ParsedStatement parsed;
    try {
        parsed = core::parse_statement(text, report.profile);
    } catch (const core::StatementFormatError& e) {
        throw UserError(e.what());
    }
    if (!parsed.errors.empty()) {
        throw UserError(format_errors(parsed.errors));
    }

    std::set<std::string> file_ibans;
    for (const auto& row : parsed.rows) {
        if (!row.own_iban.empty()) {
            file_ibans.insert(row.own_iban);
        }
    }
    if (file_ibans.size() > 1) {
        throw UserError("the file contains rows for several accounts; export one account at a "
                        "time");
    }
    const std::string file_iban = file_ibans.empty() ? "" : *file_ibans.begin();

    storage::TransactionGuard guard(db_);
    storage::AccountRepository accounts(db_);
    storage::CategoryRepository categories(db_);
    storage::TransactionRepository transactions(db_);
    storage::ImportRepository imports(db_);
    Config config(db_);

    report.account = resolve_account(options.account, file_iban);
    const auto own_names = config.own_names();
    std::set<std::string> own_ibans;
    for (const auto& a : accounts.list()) {
        if (!a.iban.empty() && a.id != report.account.id) {
            own_ibans.insert(a.iban);
        }
    }
    const auto transfer_id = transfer_category(categories);
    const auto mappings = imports.mappings(report.profile.name);

    const std::string sha256 = core::sha256_hex(bytes);
    report.previous_import = imports.find_batch_by_file(report.account.id, sha256);
    const core::Id batch_id = imports.insert_batch(
        {0, report.account.id, report.profile.name, file_name, sha256, "", 0, 0, 0});

    std::map<std::string, std::size_t> occurrences; // identical rows within this file
    for (const auto& row : parsed.rows) {
        ImportRowResult result;
        result.row = row;
        result.payee = row.payee;
        ++report.rows;

        if (row.pending) {
            result.outcome = RowOutcome::Pending;
            ++report.pending;
            report.results.push_back(std::move(result));
            continue;
        }
        if (row.amount.is_zero()) {
            result.outcome = RowOutcome::ZeroAmount;
            ++report.zero;
            report.results.push_back(std::move(result));
            continue;
        }

        const std::size_t occurrence = occurrences[core::transaction_fingerprint(row, 0)]++;
        const std::string fingerprint = core::transaction_fingerprint(row, occurrence);
        if (imports.fingerprint_exists(report.account.id, fingerprint)) {
            result.outcome = RowOutcome::Duplicate;
            ++report.duplicates;
            report.results.push_back(std::move(result));
            continue;
        }

        if (auto merchant = core::paypal_merchant(row.payee, row.purpose)) {
            result.payee = std::move(*merchant);
        }
        if (core::trim(result.payee).empty()) {
            result.payee = row.booking_text; // e.g. "ABSCHLUSS" for account fees
        }

        const bool own_transfer =
            (!row.counterparty_iban.empty() && own_ibans.contains(row.counterparty_iban)) ||
            is_own_name(row.payee, own_names);
        if (own_transfer && transfer_id) {
            // Built-in rule (no rule_id): later rule runs may re-evaluate it, bank
            // category re-mapping never overrides it.
            result.transfer = true;
            result.category_id = transfer_id;
            result.category_source = core::CategorySource::Rule;
            ++report.transfers;
        } else if (!row.bank_category.empty()) {
            const auto it = mappings.find(core::fold_case(row.bank_category));
            if (it == mappings.end()) {
                imports.register_bank_category(report.profile.name, row.bank_category);
            }
            if (it != mappings.end() && it->second.category_id) {
                result.category_id = it->second.category_id;
                result.category_source = core::CategorySource::Import;
                ++report.by_bank_category;
            } else if (it == mappings.end() || it->second.unmapped()) {
                ++report.unmapped_bank_categories[row.bank_category];
            }
        }
        if (!result.category_id) {
            ++report.uncategorized;
        }

        core::Transaction t;
        t.account_id = report.account.id;
        t.booking_date = row.booking_date;
        t.value_date = row.value_date;
        t.amount = row.amount;
        t.payee = result.payee;
        t.purpose = row.purpose;
        t.counterparty_iban = row.counterparty_iban;
        t.category_id = result.category_id;
        t.category_source = result.category_source;
        t.bank_category = row.bank_category;
        t.booking_text = row.booking_text;
        t.import_batch_id = batch_id;
        t.fingerprint = fingerprint;
        transactions.insert(t);

        result.outcome = RowOutcome::Imported;
        ++report.imported;
        report.results.push_back(std::move(result));
    }

    if (report.imported == 0) {
        imports.remove_batch(batch_id); // nothing new: do not clutter the import history
    } else {
        imports.update_batch_counts(batch_id, static_cast<std::int64_t>(report.rows),
                                    static_cast<std::int64_t>(report.imported),
                                    static_cast<std::int64_t>(report.duplicates));
        if (!options.dry_run) {
            report.batch_id = batch_id;
        }
    }
    if (!options.dry_run) {
        guard.commit();
    } // else: the guard rolls everything back
    return report;
}

core::Account ImportService::resolve_account(const std::string& name,
                                             const std::string& file_iban) {
    storage::AccountRepository accounts(db_);
    if (!core::trim(name).empty()) {
        auto account = accounts.find_by_name(core::trim(name));
        if (!account) {
            throw UserError("no account named '" + std::string(core::trim(name)) + "'");
        }
        if (!file_iban.empty() && !account->iban.empty() && account->iban != file_iban) {
            throw UserError("the file is for IBAN " + file_iban + ", but account '" +
                            account->name + "' has IBAN " + account->iban);
        }
        return *account;
    }
    if (auto by_iban = accounts.find_by_iban(file_iban)) {
        return *by_iban;
    }
    const auto all = accounts.list();
    if (all.size() == 1 && (file_iban.empty() || all.front().iban.empty())) {
        return all.front();
    }
    const std::string hint =
        file_iban.empty() ? "" : " (no account has the file's IBAN " + file_iban + ")";
    if (all.empty()) {
        throw UserError("there are no accounts yet; create one first" + hint);
    }
    throw UserError("cannot tell which account this file belongs to" + hint +
                    "; specify the account");
}

// --- Batches ----------------------------------------------------------------------------

std::vector<storage::ImportBatch> ImportService::batches() {
    return storage::ImportRepository(db_).list_batches();
}

UndoResult ImportService::undo(std::optional<core::Id> batch_id) {
    storage::TransactionGuard guard(db_);
    storage::ImportRepository imports(db_);
    std::optional<storage::ImportBatch> batch;
    if (batch_id) {
        batch = imports.find_batch(*batch_id);
        if (!batch) {
            throw UserError("no import with id " + std::to_string(*batch_id));
        }
    } else {
        const auto all = imports.list_batches();
        if (all.empty()) {
            throw UserError("there are no imports to undo");
        }
        batch = all.front();
    }
    UndoResult result;
    result.batch = *batch;
    result.edited = imports.count_edited_in_batch(batch->id);
    result.removed = imports.count_in_batch(batch->id);
    imports.remove_batch(batch->id);
    guard.commit();
    return result;
}

// --- Profiles ---------------------------------------------------------------------------

std::vector<core::ImportProfile> ImportService::profiles() {
    std::vector<core::ImportProfile> result(core::builtin_profiles().begin(),
                                            core::builtin_profiles().end());
    for (auto& p : storage::ImportRepository(db_).list_profiles()) {
        result.push_back(std::move(p));
    }
    return result;
}

core::ImportProfile ImportService::profile(std::string_view name) {
    if (const auto* builtin = core::find_builtin_profile(name)) {
        return *builtin;
    }
    if (auto custom = storage::ImportRepository(db_).find_profile(core::trim(name))) {
        return *custom;
    }
    std::string names;
    for (const auto& p : profiles()) {
        names += (names.empty() ? "" : ", ") + p.name;
    }
    throw UserError("no import profile named '" + std::string(core::trim(name)) +
                    "'; available: " + names);
}

void ImportService::add_profile(const core::ImportProfile& profile) {
    if (const std::string problem = core::validate_profile(profile); !problem.empty()) {
        throw UserError(problem);
    }
    if (core::find_builtin_profile(profile.name)) {
        throw UserError("'" + profile.name + "' is a built-in profile; choose another name");
    }
    storage::TransactionGuard guard(db_);
    storage::ImportRepository imports(db_);
    if (imports.find_profile(profile.name)) {
        throw UserError("a profile named '" + profile.name + "' already exists");
    }
    core::ImportProfile stored = profile;
    stored.builtin = false;
    stored.verified = false;
    imports.insert_profile(stored);
    guard.commit();
}

void ImportService::remove_profile(std::string_view name) {
    if (core::find_builtin_profile(name)) {
        throw UserError("built-in profiles cannot be removed");
    }
    storage::TransactionGuard guard(db_);
    storage::ImportRepository imports(db_);
    if (!imports.find_profile(core::trim(name))) {
        throw UserError("no user-defined profile named '" + std::string(core::trim(name)) + "'");
    }
    imports.remove_profile(core::trim(name));
    guard.commit();
}

core::ImportProfile ImportService::detect_profile(std::string_view bytes) {
    int best_score = 0;
    std::vector<core::ImportProfile> best;
    for (const auto& candidate : profiles()) {
        std::string text;
        try {
            text = core::decode_text(bytes, candidate.encoding);
        } catch (const std::runtime_error&) {
            continue;
        }
        const int score = core::profile_match_score(text, candidate);
        if (score > best_score) {
            best_score = score;
            best = {candidate};
        } else if (score > 0 && score == best_score) {
            best.push_back(candidate);
        }
    }
    if (best.empty()) {
        throw UserError("the file does not match any import profile; choose one with --profile "
                        "or define your own (finance import profile add --help)");
    }
    if (best.size() > 1) {
        std::string names;
        for (const auto& p : best) {
            names += (names.empty() ? "" : ", ") + p.name;
        }
        throw UserError("the file matches several profiles (" + names + "); choose one");
    }
    return best.front();
}

// --- Bank categories --------------------------------------------------------------------

std::vector<storage::BankCategoryMapping> ImportService::bank_category_mappings() {
    return storage::ImportRepository(db_).list_mappings();
}

std::int64_t ImportService::map_bank_category(std::string_view profile_name,
                                              std::string_view bank_category,
                                              std::string_view category) {
    const std::string canonical_profile = profile(profile_name).name;
    if (core::trim(bank_category).empty()) {
        throw UserError("the bank category must not be empty");
    }
    storage::TransactionGuard guard(db_);
    const auto target = storage::CategoryRepository(db_).find_by_name(core::trim(category));
    if (!target) {
        throw UserError("no category named '" + std::string(core::trim(category)) + "'");
    }
    storage::ImportRepository imports(db_);
    const storage::BankCategoryMapping mapping{
        canonical_profile, std::string(core::trim(bank_category)), target->id, false};
    imports.set_mapping(mapping);
    const auto changed = imports.apply_mapping(mapping);
    guard.commit();
    return changed;
}

std::int64_t ImportService::ignore_bank_category(std::string_view profile_name,
                                                 std::string_view bank_category) {
    const std::string canonical_profile = profile(profile_name).name;
    if (core::trim(bank_category).empty()) {
        throw UserError("the bank category must not be empty");
    }
    storage::TransactionGuard guard(db_);
    storage::ImportRepository imports(db_);
    const storage::BankCategoryMapping mapping{
        canonical_profile, std::string(core::trim(bank_category)), std::nullopt, true};
    imports.set_mapping(mapping);
    const auto changed = imports.apply_mapping(mapping);
    guard.commit();
    return changed;
}

} // namespace finance::app
