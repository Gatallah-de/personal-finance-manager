# finance: personal finance manager

[![CI](https://github.com/Gatallah-de/personal-finance-manager/actions/workflows/ci.yml/badge.svg)](https://github.com/Gatallah-de/personal-finance-manager/actions/workflows/ci.yml)

A local-first personal finance tool for the terminal, written in C++20. It imports bank CSV
exports, categorises transactions with editable rules, tracks monthly budgets and recurring
payments, and shows reports both in an interactive terminal UI and through a scriptable CLI.
Your data stays in a single SQLite file on your machine.

> **Status: early development (milestone M1 of M6).** Accounts, categories and transactions
> work from the command line; bank import, rules, the terminal UI, budgets and reports follow
> milestone by milestone (see [Roadmap](#roadmap)).
> The original console app this project started from is preserved at tag
> [`v0.1-legacy`](https://github.com/Gatallah-de/personal-finance-manager/tree/v0.1-legacy).

## Planned features

- Import bank CSV exports with configurable formats and presets, with duplicate detection
- Rule-based auto-categorisation (e.g. `REWE` → Groceries)
- Add, edit, delete and full-text search transactions
- Monthly budgets per category with warnings
- Recurring transactions, including detection from imports
- Reports: month overview, top categories, 12-month trend, as tables and bar charts; CSV export
- Terminal UI (`finance`) and scriptable CLI (`finance import …`, `finance report --month 2026-06`)

## Usage

```bash
finance account add Girokonto --iban "DE89 3704 0044 0532 0130 00"
finance tx add --expense 12,50 --payee "REWE" --category Groceries --date 2026-06-03
finance tx add --income 2500 --payee "Employer" --category Salary
finance tx list --from 2026-06-01 --to 2026-06-30
finance tx search rewe                       # full text, prefix match, ignores accents
finance tx list --uncategorized --format csv > todo.csv
finance tx edit 2 --category "Dining out" --amount=-9.50
finance tx delete 2
finance category list
finance account list                         # with balances
finance info                                 # database location and summary
```

Amounts may be typed as `12.50`, `12,50` or `1.234,56`; ambiguous input such as `1.234` is
rejected instead of guessed. Run `finance <command> --help` for all options.

The database is a single SQLite file: `%APPDATA%\finance\finance.db` on Windows,
`~/.local/share/finance/finance.db` on Linux (or `$XDG_DATA_HOME`). Override it with
`--db PATH` or the `FINANCE_DB` environment variable.

## Tech stack

C++20 · CMake · SQLite (FTS5) · FTXUI · CLI11 · Catch2 · GitHub Actions (Linux, Windows MSVC, MSYS2).
Money is stored as integer cents. See [docs/architecture.md](docs/architecture.md).

## Building

Requirements: a C++20 compiler (GCC 13+, Clang 17+ or MSVC 2022), CMake 3.25+ and Ninja.
Dependencies are downloaded automatically by CMake on first configure.

```bash
cmake --preset release
cmake --build --preset release
./build/release/bin/finance --version
```

Run the tests with the debug preset:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

**Windows (MSYS2 UCRT64):** install the toolchain once, then use the commands above from the
UCRT64 terminal:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}
```

The MinGW build is linked statically, so `finance.exe` runs from any shell.

**Windows (MSVC):** run the commands from a *Developer PowerShell for VS 2022*.

## Roadmap

| Milestone | Scope | Status |
|---|---|---|
| M0 | Repository setup, CMake skeleton, CI | ✅ |
| M1 | Core types, SQLite storage, transactions CLI | ✅ |
| M2 | Bank CSV import with presets and duplicate detection | |
| M3 | Rule-based categorisation | |
| M4 | Interactive terminal UI | |
| M5 | Budgets and reports | |
| M6 | Recurring transactions, release binaries | |

## License

[MIT](LICENSE)
