#include "../support/temp_dir.hpp"
#include <finance/storage/account_repository.hpp>
#include <finance/storage/category_repository.hpp>
#include <finance/storage/database.hpp>
#include <finance/storage/migrations.hpp>
#include <finance/storage/transaction_repository.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace finance;
using namespace std::chrono;
using core::Money;

namespace {

storage::Database migrated_memory_db() {
    auto db = storage::Database::open_in_memory();
    storage::migrate(db);
    return db;
}

core::Transaction make_transaction(core::Id account_id, year_month_day date, std::int64_t cents,
                                   std::string payee, std::string purpose = "") {
    core::Transaction t;
    t.account_id = account_id;
    t.booking_date = date;
    t.amount = Money::from_cents(cents);
    t.payee = std::move(payee);
    t.purpose = std::move(purpose);
    return t;
}

} // namespace

TEST_CASE("migrations are numbered 1..N without gaps", "[storage][migrations]") {
    const auto migrations = storage::builtin_migrations();
    REQUIRE_FALSE(migrations.empty());
    for (std::size_t i = 0; i < migrations.size(); ++i) {
        CHECK(migrations[i].version == static_cast<int>(i + 1));
        CHECK_FALSE(migrations[i].sql.empty());
    }
}

TEST_CASE("migrate brings a new database to the latest version and is idempotent",
          "[storage][migrations]") {
    auto db = storage::Database::open_in_memory();
    CHECK(storage::schema_version(db) == 0);
    storage::migrate(db);
    const int latest = storage::builtin_migrations().back().version;
    CHECK(storage::schema_version(db) == latest);
    storage::migrate(db); // second run: nothing to do, no error
    CHECK(storage::schema_version(db) == latest);
}

TEST_CASE("migration 0003 rebuilds transactions without losing data", "[storage][migrations]") {
    auto db = storage::Database::open_in_memory();
    storage::migrate(db, 2);
    REQUIRE(storage::schema_version(db) == 2);
    db.exec("INSERT INTO accounts (id, name) VALUES (1, 'Giro');"
            "INSERT INTO transactions (id, account_id, booking_date, amount_cents, payee, notes, "
            "category_id, category_source, created_at, updated_at) VALUES "
            "(7, 1, '2026-06-03', -1250, 'REWE', 'weekly shop', "
            "(SELECT id FROM categories WHERE name = 'Groceries'), 'manual', "
            "'2026-06-03T10:00:00Z', '2026-06-04T10:00:00Z');");

    storage::migrate(db);
    storage::TransactionRepository repo(db);
    const auto t = repo.find(7);
    REQUIRE(t.has_value());
    CHECK(t->payee == "REWE");
    CHECK(t->notes == "weekly shop");
    CHECK(t->amount == Money::from_cents(-1250));
    CHECK(t->category_source == core::CategorySource::Manual);
    CHECK(t->bank_category.empty());

    // Indexes, triggers and full-text search work on the rebuilt table.
    storage::TransactionFilter search;
    search.search = "weekly";
    CHECK(repo.query(search).size() == 1);
    storage::CategoryRepository(db).remove(*t->category_id);
    CHECK(repo.find(7)->category_source == core::CategorySource::None);
    auto check = db.prepare("PRAGMA foreign_key_check");
    CHECK_FALSE(check.step());
    auto integrity = db.prepare("PRAGMA integrity_check");
    REQUIRE(integrity.step());
    CHECK(integrity.column_text(0) == "ok");

    // The new 'import' source is accepted.
    auto imported = *repo.find(7);
    imported.category_id = storage::CategoryRepository(db).find_by_name("Other")->id;
    imported.category_source = core::CategorySource::Import;
    CHECK_NOTHROW(repo.update(imported));
}

TEST_CASE("migrate refuses a database from a newer program version", "[storage][migrations]") {
    auto db = storage::Database::open_in_memory();
    db.exec("PRAGMA user_version = 9999");
    CHECK_THROWS_AS(storage::migrate(db), storage::DatabaseError);
}

TEST_CASE("a file database persists across connections", "[storage]") {
    test::TempDir dir;
    const auto path = dir.path() / "Ünïcode folder" / "finance.db";
    std::filesystem::create_directories(path.parent_path());
    {
        auto db = storage::Database::open(path);
        storage::migrate(db);
        storage::AccountRepository(db).insert({0, "Giro", "", "EUR"});
    }
    auto db = storage::Database::open(path);
    CHECK(storage::schema_version(db) == storage::builtin_migrations().back().version);
    CHECK(storage::AccountRepository(db).find_by_name("giro").has_value());
}

TEST_CASE("TransactionGuard rolls back unless committed", "[storage]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    {
        storage::TransactionGuard guard(db);
        accounts.insert({0, "Rolled back", "", "EUR"});
    }
    CHECK(accounts.list().empty());
    {
        storage::TransactionGuard guard(db);
        accounts.insert({0, "Kept", "", "EUR"});
        guard.commit();
    }
    CHECK(accounts.list().size() == 1);
}

TEST_CASE("TransactionGuard nests with savepoints", "[storage]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    {
        storage::TransactionGuard outer(db);
        accounts.insert({0, "Outer", "", "EUR"});
        {
            storage::TransactionGuard inner(db);
            accounts.insert({0, "Inner rolled back", "", "EUR"});
        }
        {
            storage::TransactionGuard inner(db);
            accounts.insert({0, "Inner kept", "", "EUR"});
            inner.commit();
        }
        CHECK(db.in_transaction());
        CHECK(accounts.list().size() == 2);
        outer.commit();
    }
    CHECK_FALSE(db.in_transaction());
    CHECK(accounts.list().size() == 2);
    {
        // The outer guard decides: an inner commit is undone by an outer rollback.
        storage::TransactionGuard outer(db);
        storage::TransactionGuard inner(db);
        accounts.insert({0, "Undone", "", "EUR"});
        inner.commit();
    }
    CHECK(accounts.list().size() == 2);
}

TEST_CASE("constraint violations raise ConstraintError", "[storage]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    accounts.insert({0, "Giro", "", "EUR"});
    CHECK_THROWS_AS(accounts.insert({0, "GIRO", "", "EUR"}), storage::ConstraintError);
    CHECK_THROWS_AS(accounts.insert({0, "Bad currency", "", "EURO"}), storage::ConstraintError);
}

TEST_CASE("default categories are seeded", "[storage]") {
    auto db = migrated_memory_db();
    storage::CategoryRepository categories(db);
    const auto groceries = categories.find_by_name("groceries");
    REQUIRE(groceries.has_value());
    CHECK(groceries->kind == core::CategoryKind::Expense);
    CHECK(categories.find_by_name("Salary")->kind == core::CategoryKind::Income);
}

TEST_CASE("transactions: insert, find, update, remove", "[storage][transactions]") {
    auto db = migrated_memory_db();
    const auto account = storage::AccountRepository(db).insert({0, "Giro", "", "EUR"});
    const auto groceries = storage::CategoryRepository(db).find_by_name("Groceries")->id;
    storage::TransactionRepository repo(db);

    auto t = make_transaction(account, 2026y / June / 3d, -1250, "REWE", "Einkauf");
    t.value_date = 2026y / June / 4d;
    t.category_id = groceries;
    t.category_source = core::CategorySource::Manual;
    t.id = repo.insert(t);

    auto found = repo.find(t.id);
    REQUIRE(found.has_value());
    CHECK(found->amount == Money::from_cents(-1250));
    CHECK(found->booking_date == 2026y / June / 3d);
    CHECK(found->value_date == 2026y / June / 4d);
    CHECK(found->category_id == groceries);
    CHECK(found->category_source == core::CategorySource::Manual);
    CHECK_FALSE(found->fingerprint.has_value());

    found->payee = "REWE Markt";
    found->amount = Money::from_cents(-1399);
    repo.update(*found);
    CHECK(repo.find(t.id)->payee == "REWE Markt");
    CHECK(repo.find(t.id)->amount == Money::from_cents(-1399));

    repo.remove(t.id);
    CHECK_FALSE(repo.find(t.id).has_value());
}

TEST_CASE("schema enforces category consistency and protects accounts in use",
          "[storage][transactions]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    const auto account = accounts.insert({0, "Giro", "", "EUR"});
    storage::TransactionRepository repo(db);

    auto t = make_transaction(account, 2026y / June / 3d, -100, "X");
    t.category_source = core::CategorySource::Manual; // source without category
    CHECK_THROWS_AS(repo.insert(t), storage::ConstraintError);

    repo.insert(make_transaction(account, 2026y / June / 3d, -100, "X"));
    CHECK_THROWS_AS(accounts.remove(account), storage::ConstraintError);
}

TEST_CASE("deleting a category leaves its transactions uncategorised", "[storage][transactions]") {
    auto db = migrated_memory_db();
    const auto account = storage::AccountRepository(db).insert({0, "Giro", "", "EUR"});
    storage::CategoryRepository categories(db);
    const auto groceries = categories.find_by_name("Groceries")->id;
    storage::TransactionRepository repo(db);
    auto t = make_transaction(account, 2026y / June / 3d, -100, "REWE");
    t.category_id = groceries;
    t.category_source = core::CategorySource::Rule;
    t.id = repo.insert(t);

    categories.remove(groceries);
    const auto after = repo.find(t.id);
    CHECK_FALSE(after->category_id.has_value());
    CHECK(after->category_source == core::CategorySource::None);
}

TEST_CASE("imported fingerprints are unique per account", "[storage][transactions]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    const auto giro = accounts.insert({0, "Giro", "", "EUR"});
    const auto savings = accounts.insert({0, "Savings", "", "EUR"});
    storage::TransactionRepository repo(db);

    auto t = make_transaction(giro, 2026y / June / 3d, -100, "X");
    t.fingerprint = "abc";
    repo.insert(t);
    CHECK_THROWS_AS(repo.insert(t), storage::ConstraintError);
    t.account_id = savings;
    CHECK_NOTHROW(repo.insert(t)); // same fingerprint, other account: fine

    // Manual entries have no fingerprint, so identical ones may coexist.
    auto manual = make_transaction(giro, 2026y / June / 3d, -450, "Café");
    repo.insert(manual);
    CHECK_NOTHROW(repo.insert(manual));
}

TEST_CASE("query filters, ordering and limit", "[storage][transactions]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    const auto giro = accounts.insert({0, "Giro", "", "EUR"});
    const auto savings = accounts.insert({0, "Savings", "", "EUR"});
    const auto groceries = storage::CategoryRepository(db).find_by_name("Groceries")->id;
    storage::TransactionRepository repo(db);

    auto rewe = make_transaction(giro, 2026y / June / 3d, -2500, "REWE");
    rewe.category_id = groceries;
    rewe.category_source = core::CategorySource::Manual;
    repo.insert(rewe);
    repo.insert(make_transaction(giro, 2026y / June / 1d, 250000, "Employer"));
    repo.insert(make_transaction(giro, 2026y / May / 28d, -8000, "Stadtwerke"));
    repo.insert(make_transaction(savings, 2026y / June / 2d, 10000, "Transfer"));

    storage::TransactionFilter all;
    const auto everything = repo.query(all);
    REQUIRE(everything.size() == 4);
    CHECK(everything.front().payee == "REWE"); // newest first
    CHECK(everything.back().payee == "Stadtwerke");

    storage::TransactionFilter f;
    f.account_id = savings;
    CHECK(repo.query(f).size() == 1);

    f = {};
    f.category_id = groceries;
    CHECK(repo.query(f).size() == 1);

    f = {};
    f.uncategorized_only = true;
    CHECK(repo.query(f).size() == 3);

    f = {};
    f.from = 2026y / June / 1d;
    f.to = 2026y / June / 2d;
    CHECK(repo.query(f).size() == 2);

    f = {};
    f.max_amount = Money::from_cents(-1);
    CHECK(repo.query(f).size() == 2); // only money out

    f = {};
    f.min_amount = Money::from_cents(-3000);
    f.max_amount = Money::from_cents(-1000);
    CHECK(repo.query(f).front().payee == "REWE");

    f = {};
    f.limit = 2;
    CHECK(repo.query(f).size() == 2);
}

TEST_CASE("full-text search: prefix, case, diacritics, updates and deletes",
          "[storage][transactions][search]") {
    auto db = migrated_memory_db();
    const auto giro = storage::AccountRepository(db).insert({0, "Giro", "", "EUR"});
    storage::TransactionRepository repo(db);
    const auto baecker =
        repo.insert(make_transaction(giro, 2026y / June / 3d, -350, "Bäckerei Müller", "Brötchen"));
    repo.insert(make_transaction(giro, 2026y / June / 4d, -2500, "REWE Markt GmbH", "Einkauf"));

    const auto search = [&](std::string text) {
        storage::TransactionFilter f;
        f.search = std::move(text);
        return repo.query(f).size();
    };
    CHECK(search("rewe") == 1);
    CHECK(search("REW") == 1);           // prefix
    CHECK(search("backerei") == 1);      // diacritics removed
    CHECK(search("MÜLLER") == 1);        // case-insensitive beyond ASCII
    CHECK(search("brot") == 1);          // purpose is searched too
    CHECK(search("markt rewe") == 1);    // all words, any order
    CHECK(search("rewe brötchen") == 0); // words must all match one transaction
    CHECK(search("\"unbalanced") == 0);  // FTS syntax is neutralised, no error
    CHECK(search("OR AND NOT") == 0);
    CHECK(search("   ") == 2); // blank search = no filter

    auto t = *repo.find(baecker);
    t.notes = "Sonntagsfrühstück";
    t.payee = "Konditorei";
    repo.update(t);
    CHECK(search("backerei") == 0);
    CHECK(search("konditorei") == 1);
    CHECK(search("sonntags") == 1);

    repo.remove(baecker);
    CHECK(search("konditorei") == 0);
}

TEST_CASE("to_fts5_query quotes every word", "[storage][search]") {
    CHECK(storage::to_fts5_query("rewe markt") == "\"rewe\"* \"markt\"*");
    CHECK(storage::to_fts5_query("  a\"b  ") == "\"a\"\"b\"*");
    CHECK(storage::to_fts5_query("").empty());
}

TEST_CASE("account stats include empty accounts", "[storage]") {
    auto db = migrated_memory_db();
    storage::AccountRepository accounts(db);
    const auto giro = accounts.insert({0, "Giro", "", "EUR"});
    accounts.insert({0, "Empty", "", "EUR"});
    storage::TransactionRepository repo(db);
    repo.insert(make_transaction(giro, 2026y / June / 1d, 1000, "A"));
    repo.insert(make_transaction(giro, 2026y / June / 2d, -250, "B"));

    const auto stats = accounts.stats();
    REQUIRE(stats.size() == 2);
    CHECK(stats[0].transaction_count == 0); // "Empty" sorts first
    CHECK(stats[1].transaction_count == 2);
    CHECK(stats[1].balance == Money::from_cents(750));
}
