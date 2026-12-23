#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace finance::storage {

/// Any SQLite failure. `code()` is the extended SQLite result code.
class DatabaseError : public std::runtime_error {
public:
    DatabaseError(const std::string& message, int code)
        : std::runtime_error(message), code_(code) {}
    [[nodiscard]] int code() const noexcept { return code_; }

private:
    int code_;
};

/// A UNIQUE, CHECK, NOT NULL or FOREIGN KEY constraint was violated.
class ConstraintError : public DatabaseError {
public:
    using DatabaseError::DatabaseError;
};

/// A prepared statement. Parameters are 1-based, columns 0-based (as in SQLite).
class Statement {
public:
    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    ~Statement();

    Statement& bind(int index, std::int64_t value);
    Statement& bind(int index, std::string_view value); // copied by SQLite
    Statement& bind_null(int index);
    template <typename T>
    Statement& bind(int index, const std::optional<T>& value) {
        return value ? bind(index, *value) : bind_null(index);
    }

    /// Advances to the next row. Returns false when done.
    bool step();
    /// Runs a statement that returns no rows, then resets it.
    void run();
    void reset();

    [[nodiscard]] bool column_is_null(int column) const;
    [[nodiscard]] std::int64_t column_int64(int column) const;
    [[nodiscard]] std::string column_text(int column) const;
    [[nodiscard]] std::optional<std::int64_t> column_optional_int64(int column) const;
    [[nodiscard]] std::optional<std::string> column_optional_text(int column) const;

private:
    friend class Database;
    Statement(sqlite3_stmt* statement, sqlite3* db) noexcept : stmt_(statement), db_(db) {}
    sqlite3_stmt* stmt_;
    sqlite3* db_;
};

/// An open SQLite connection with foreign keys on, a busy timeout and (for files) WAL.
class Database {
public:
    /// Opens or creates a database file. The parent directory must exist.
    static Database open(const std::filesystem::path& path);
    static Database open_in_memory();

    Database(Database&& other) noexcept;
    Database& operator=(Database&& other) noexcept;
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    ~Database();

    /// Executes one or more SQL statements that return no data.
    void exec(std::string_view sql);
    Statement prepare(std::string_view sql);

    [[nodiscard]] std::int64_t last_insert_rowid() const noexcept;
    /// Rows changed by the most recent INSERT, UPDATE or DELETE.
    [[nodiscard]] std::int64_t changes() const noexcept;
    /// Whether a transaction is open (BEGIN without COMMIT/ROLLBACK yet).
    [[nodiscard]] bool in_transaction() const noexcept;

private:
    explicit Database(sqlite3* db) noexcept : db_(db) {}
    sqlite3* db_;
};

/// RAII write transaction: BEGIN IMMEDIATE on construction, ROLLBACK unless commit() was called.
/// Inside another guard it uses a savepoint instead, so services that write atomically can be
/// combined into a larger atomic operation; the outer guard decides what is finally committed.
class TransactionGuard {
public:
    explicit TransactionGuard(Database& db);
    TransactionGuard(const TransactionGuard&) = delete;
    TransactionGuard& operator=(const TransactionGuard&) = delete;
    ~TransactionGuard();

    void commit();

private:
    Database& db_;
    bool nested_ = false;
    bool finished_ = false;
};

} // namespace finance::storage
