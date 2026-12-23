#include <finance/storage/database.hpp>

#include <climits>
#include <sqlite3.h>

#include <cstdint>
#include <utility>

namespace finance::storage {

namespace {

[[noreturn]] void throw_error(int code, const std::string& message) {
    if ((code & 0xFF) == SQLITE_CONSTRAINT) {
        throw ConstraintError(message, code);
    }
    throw DatabaseError(message, code);
}

[[noreturn]] void throw_last_error(sqlite3* db, int code, std::string_view context) {
    throw_error(code, std::string(context) + ": " + sqlite3_errmsg(db));
}

// SQLITE_TRANSIENT without the macro's C-style cast: tells SQLite to copy bound text.
const auto kTransient = reinterpret_cast<sqlite3_destructor_type>(static_cast<std::intptr_t>(-1));

} // namespace

// --- Statement --------------------------------------------------------------------------

Statement::Statement(Statement&& other) noexcept
    : stmt_(std::exchange(other.stmt_, nullptr)), db_(other.db_) {}

Statement& Statement::operator=(Statement&& other) noexcept {
    if (this != &other) {
        sqlite3_finalize(stmt_);
        stmt_ = std::exchange(other.stmt_, nullptr);
        db_ = other.db_;
    }
    return *this;
}

Statement::~Statement() {
    sqlite3_finalize(stmt_);
}

Statement& Statement::bind(int index, std::int64_t value) {
    const int rc = sqlite3_bind_int64(stmt_, index, value);
    if (rc != SQLITE_OK) {
        throw_last_error(db_, rc, "bind");
    }
    return *this;
}

Statement& Statement::bind(int index, std::string_view value) {
    const int rc =
        sqlite3_bind_text64(stmt_, index, value.data(), value.size(), kTransient, SQLITE_UTF8);
    if (rc != SQLITE_OK) {
        throw_last_error(db_, rc, "bind");
    }
    return *this;
}

Statement& Statement::bind_null(int index) {
    const int rc = sqlite3_bind_null(stmt_, index);
    if (rc != SQLITE_OK) {
        throw_last_error(db_, rc, "bind");
    }
    return *this;
}

bool Statement::step() {
    const int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) {
        return true;
    }
    if (rc == SQLITE_DONE) {
        return false;
    }
    // Reset so the statement can be reused after a failed step (e.g. constraint violation).
    std::string message = sqlite3_errmsg(db_);
    sqlite3_reset(stmt_);
    throw_error(rc, message);
}

void Statement::run() {
    while (step()) {
    }
    reset();
}

void Statement::reset() {
    sqlite3_reset(stmt_);
    sqlite3_clear_bindings(stmt_);
}

bool Statement::column_is_null(int column) const {
    return sqlite3_column_type(stmt_, column) == SQLITE_NULL;
}

std::int64_t Statement::column_int64(int column) const {
    return sqlite3_column_int64(stmt_, column);
}

std::string Statement::column_text(int column) const {
    const auto* text = sqlite3_column_text(stmt_, column);
    if (text == nullptr) {
        return {};
    }
    const auto size = static_cast<std::size_t>(sqlite3_column_bytes(stmt_, column));
    return std::string(reinterpret_cast<const char*>(text), size);
}

std::optional<std::int64_t> Statement::column_optional_int64(int column) const {
    if (column_is_null(column)) {
        return std::nullopt;
    }
    return column_int64(column);
}

std::optional<std::string> Statement::column_optional_text(int column) const {
    if (column_is_null(column)) {
        return std::nullopt;
    }
    return column_text(column);
}

// --- Database ---------------------------------------------------------------------------

namespace {

sqlite3* open_raw(const std::string& filename) {
    sqlite3* db = nullptr;
    const int rc = sqlite3_open_v2(
        filename.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_EXRESCODE,
        nullptr);
    if (rc != SQLITE_OK) {
        std::string message = db != nullptr ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
        sqlite3_close(db);
        throw DatabaseError("cannot open database '" + filename + "': " + message, rc);
    }
    return db;
}

} // namespace

Database Database::open(const std::filesystem::path& path) {
    // SQLite expects UTF-8 file names on every platform.
    const auto utf8 = path.u8string();
    Database db(open_raw(std::string(utf8.begin(), utf8.end())));
    db.exec("PRAGMA foreign_keys = ON; PRAGMA busy_timeout = 5000; PRAGMA journal_mode = WAL;");
    return db;
}

Database Database::open_in_memory() {
    Database db(open_raw(":memory:"));
    db.exec("PRAGMA foreign_keys = ON;");
    return db;
}

Database::Database(Database&& other) noexcept : db_(std::exchange(other.db_, nullptr)) {}

Database& Database::operator=(Database&& other) noexcept {
    if (this != &other) {
        sqlite3_close_v2(db_);
        db_ = std::exchange(other.db_, nullptr);
    }
    return *this;
}

Database::~Database() {
    sqlite3_close_v2(db_);
}

void Database::exec(std::string_view sql) {
    char* error = nullptr;
    const int rc = sqlite3_exec(db_, std::string(sql).c_str(), nullptr, nullptr, &error);
    if (rc != SQLITE_OK) {
        std::string message = error != nullptr ? error : sqlite3_errstr(rc);
        sqlite3_free(error);
        throw_error(rc, message);
    }
}

Statement Database::prepare(std::string_view sql) {
    if (sql.size() > static_cast<std::size_t>(INT_MAX)) {
        throw DatabaseError("SQL statement too long", SQLITE_TOOBIG);
    }
    sqlite3_stmt* statement = nullptr;
    const int rc =
        sqlite3_prepare_v2(db_, sql.data(), static_cast<int>(sql.size()), &statement, nullptr);
    if (rc != SQLITE_OK) {
        throw_last_error(db_, rc, "prepare");
    }
    return Statement(statement, db_);
}

std::int64_t Database::last_insert_rowid() const noexcept {
    return sqlite3_last_insert_rowid(db_);
}

std::int64_t Database::changes() const noexcept {
    return sqlite3_changes64(db_);
}

bool Database::in_transaction() const noexcept {
    return sqlite3_get_autocommit(db_) == 0;
}

// --- TransactionGuard -------------------------------------------------------------------

TransactionGuard::TransactionGuard(Database& db) : db_(db), nested_(db.in_transaction()) {
    db_.exec(nested_ ? "SAVEPOINT nested_guard" : "BEGIN IMMEDIATE");
}

TransactionGuard::~TransactionGuard() {
    if (!finished_) {
        try {
            db_.exec(nested_ ? "ROLLBACK TO nested_guard; RELEASE nested_guard" : "ROLLBACK");
        } catch (...) { // NOLINT(bugprone-empty-catch): nothing sensible to do in a destructor
        }
    }
}

void TransactionGuard::commit() {
    db_.exec(nested_ ? "RELEASE nested_guard" : "COMMIT");
    finished_ = true;
}

} // namespace finance::storage
