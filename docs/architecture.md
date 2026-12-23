# Architecture

`finance` is a single binary. Without arguments it opens the terminal UI (FTXUI);
with a subcommand it is a scriptable CLI (`finance import …`, `finance report --month 2026-06`).
Both front ends are thin layers over one library.

```
           ┌──────────────┐    ┌──────────────┐
           │  cli (CLI11) │    │  tui (FTXUI) │     parsing and rendering only
           └──────┬───────┘    └──────┬───────┘
                  └────────┬──────────┘
                    ┌──────▼──────┐
                    │     app     │   use cases: import, reports, budgets, recurring, transactions
                    └──┬───────┬──┘
              ┌────────▼─┐   ┌─▼─────────┐
              │   core   │   │  storage  │
              └──────────┘   └───────────┘
```

| Module | Responsibility | Depends on |
|---|---|---|
| `core` | Pure logic, no I/O: `Money` (int64 cents), dates (`<chrono>`), CSV reader, import profiles, duplicate fingerprints, rule matching, recurring detection, budget evaluation | — |
| `storage` | RAII SQLite wrapper, migrations (`PRAGMA user_version`), repositories, FTS5 search | core, SQLite |
| `app` | Use cases with validation and name resolution (`Ledger` for accounts, categories and transactions; import, report and budget services follow); each write runs in one database transaction | core, storage |
| `cli` | Subcommands and output formatting (table / CSV) | app, CLI11 |
| `tui` | Screens and view-models | app, FTXUI |

## Conventions

- **Money** is a signed `int64_t` number of cents. Expenses are negative. Floating point is never used for amounts.
- **Dates** are stored as ISO `YYYY-MM-DD` text; months as `YYYY-MM`.
- **Database** lives in `%APPDATA%\finance\finance.db` (Windows) or `$XDG_DATA_HOME/finance/finance.db` (Linux); `--db` overrides.
- **Dependencies** are fetched by CMake (`cmake/Dependencies.cmake`), pinned to exact releases and verified by hash.

## Database schema

Migrations live in `resources/migrations/NNNN_name.sql`, are embedded into the binary at build
time and are applied in order on startup (`PRAGMA user_version` records the current version).
A database written by a newer version of the program is refused rather than modified.
All tables except the FTS index are `STRICT`. Implemented so far: `0001_init`,
`0002_default_categories`, `0003_import` (rebuilds `transactions` with the bank fields; adds
`import_profiles` and `bank_categories`) and `0004_sparkasse_categories` (default mapping of
Sparkasse categories).

```sql
accounts        (id, name UNIQUE, iban, currency DEFAULT 'EUR', created_at)
categories      (id, name UNIQUE, parent_id NULL, kind IN ('expense','income','transfer'))
transactions    (id, account_id, booking_date, value_date, amount_cents, payee, purpose,
                 counterparty_iban, bank_category, booking_text, notes, category_id NULL,
                 category_source IN ('none','rule','import','manual'), rule_id NULL, recurring_id NULL,
                 import_batch_id NULL, fingerprint, created_at, updated_at,
                 UNIQUE(account_id, fingerprint))
transactions_fts  FTS5(payee, purpose, notes) kept in sync by triggers
import_profiles (name PRIMARY KEY, label, encoding, delimiter, quote, date_format, decimal_sep,
                 thousands_sep, col_* column names by header, pending_marker)
                 -- user-defined only; built-in presets live in code
bank_categories (profile, name, category_id NULL, ignored, PRIMARY KEY(profile, name))
import_batches  (id, account_id, profile, file_name, file_sha256, imported_at,
                 rows_total, rows_imported, rows_duplicate)
rules           (id, priority, enabled, field, match_type IN ('contains','equals','regex'),
                 pattern, amount_min_cents, amount_max_cents, account_id NULL, category_id)
budgets         (id, category_id, amount_cents, valid_from 'YYYY-MM', UNIQUE(category_id, valid_from))
recurring       (id, name, account_id, category_id, amount_cents, tolerance_cents, payee_pattern,
                 frequency IN ('weekly','monthly','quarterly','yearly'), anchor_date, next_due,
                 auto_create, active)
settings        (key PRIMARY KEY, value)
```

- **Duplicate detection:** `fingerprint` hashes booking date, amount and normalised (case- and
  space-insensitive) payee/purpose, plus an occurrence counter for identical rows in one file;
  it is unique per account. Re-importing an
  overlapping export adds nothing; two genuine identical purchases on one day are both kept.
- **Import flow:** decode (UTF-8 / Windows-1252) → parse CSV → locate header → map columns by
  profile → skip pending and zero rows → fingerprint → enrich (PayPal merchant, booking text as
  payee fallback) → categorise (own transfer → `Transfer`; else bank category mapping, source
  `import`) → insert, all in one SQLite transaction tied to an `import_batches` row so
  `import undo` can remove it. A dry run rolls the transaction back.
- **Categories:** a manually set category is never overwritten by rules or bank mappings.
  Automatic categorisation (`app::Categorizer`) decides in this order: transfer between own
  accounts (built-in rule: source `rule`, `rule_id` NULL) > first matching user rule (source
  `rule`, `rule_id` set) > bank category mapping (source `import`) > none. Any change to the
  rules re-runs it over all non-manual transactions in the same SQLite transaction, without
  touching `updated_at` (re-categorisation is not a user edit). Regex rules use
  `std::wregex` on case-folded text, so `.` matches one character even for umlauts. A CHECK constraint
  keeps `category_id` and `category_source` consistent, and deleting a category leaves its
  transactions uncategorised.
- **Search:** FTS5 with `unicode61 remove_diacritics 2`, so "backerei" finds "Bäckerei"; user
  input is quoted word by word, so FTS syntax characters cannot break or inject a query.
- **Budgets:** the amount for a month is the row with the latest `valid_from` not after that month.
- **Recurring detection:** groups by normalised payee and proposes series with at least three
  occurrences, regular spacing and similar amounts; the user confirms them.

## Milestones

| | Scope |
|---|---|
| M0 | Repository hygiene, CMake skeleton, dependencies, CI on Linux, Windows (MSVC) and MSYS2 |
| M1 | Core types, SQLite storage, migrations, accounts/categories/transactions, CLI add/edit/delete/list/search |
| M2 | CSV import: configurable profiles, bank presets, encodings, duplicate detection, undo |
| M3 | Rule-based categorisation |
| M4 | Terminal UI: transactions, search, editing, import wizard, rules editor |
| M5 | Budgets and reports (tables, bar charts, CSV export) |
| M6 | Recurring transactions and detection; release binaries |

## Reports and budgets

- `storage::ReportRepository::totals` is the one report query: sums per month, category and
  sign, filtered by period, currency and optionally account. Everything else is computed in
  `app::ReportService` from those rows, so all reports classify transactions the same way:
  by the category's kind (income, expense, transfer), and by sign when uncategorised.
- Shares are relative to gross spending (or income), so an expense category that ends a month
  positive (a large refund) gets 0 % instead of pushing the others past 100 %.
- Budgets use the existing `budgets` table: a month uses the row with the latest `valid_from`
  not after it. `budget set --from` inserts or replaces that month's row, so earlier months
  keep their amount. Levels: below 80 % ok, from 80 % warning, from 100 % exceeded.
- The display number format (`number_format` setting, default `de`) is applied in the CLI and
  TUI only; CSV output and the database are unaffected.

## Recurring payments

- **Core** (`core/recurring`): frequencies and date stepping (a monthly payment anchored on
  the 31st falls on the last day of shorter months), payee and amount matching, and
  `detect_recurring`, a pure function over bookings, unit-tested without a database.
- **Detection:** group bookings by account, cleaned payee and sign; take the median interval
  to pick the frequency; require three quarters of the intervals and of the amounts to fit
  (one skipped month or a single odd amount is tolerated); drop series whose last booking is
  overdue by more than one and a half periods plus the match window, judged against the latest
  booking in the database rather than today, so old exports work too.
- **Linking** (`app::RecurringService`): `transactions.recurring_id` links a booking to its
  payment. Linking moves `next_due` to the occurrence after the one nearest to the latest
  booking (a booking a few days early or late pays that occurrence); it never moves
  backwards. `sync` runs after imports and before recurring commands.
- **Auto-create** writes ordinary transactions with a marker note. When an imported booking
  is linked to the same payment within the match window, it replaces the marked entry, so an
  account that is also imported never shows the payment twice. Manual entries without the
  note are never replaced.
- **Atomicity:** `TransactionGuard` nests through savepoints, so `run` can combine
  `Ledger::add_transaction` (which has its own guard) with linking and the due-date update in
  one transaction, and a dry run rolls all of it back.

## Releases

`.github/workflows/release.yml` runs on `v*.*.*` tags: it checks that the tag matches the
CMake project version, builds and tests a static MinGW `finance.exe` and a Linux binary
(GCC 13 on Ubuntu 22.04 with `FINANCE_PORTABLE`, so it depends only on glibc 2.35+), and
publishes both with SHA-256 checksums. On pull requests that touch the build it runs without
publishing.

## Terminal UI

`src/tui` is split in two:

- **View-models** (`models.hpp`): `TransactionListModel`, `TransactionForm`, `ImportWizard`,
  `RulesModel`, `ReportsModel` and `RecurringModel` hold all screen state (filters, selection, form fields) and call the app
  services. They know nothing about FTXUI and are unit-tested directly; service errors become
  a status message instead of an exception.
- **Components** (`components.hpp`, `app.cpp`): FTXUI widgets bound to the view-model fields.
  `make_app` builds the tree without a terminal, so tests drive it with synthetic key events
  and check the rendered screen. `run` adds the full-screen event loop.

Lists use a small custom component instead of `ftxui::Menu`, because an empty Menu cannot take
the focus and FTXUI then drops every key event. Manual checks for real terminals are listed in
[`tui-checklist.md`](tui-checklist.md).
