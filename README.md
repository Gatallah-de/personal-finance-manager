# finance: personal finance manager

[![CI](https://github.com/Gatallah-de/personal-finance-manager/actions/workflows/ci.yml/badge.svg)](https://github.com/Gatallah-de/personal-finance-manager/actions/workflows/ci.yml)

A local-first personal finance tool for the terminal, written in C++20. It imports bank CSV
exports, categorises transactions with editable rules, tracks monthly budgets and recurring
payments, and shows reports both in an interactive terminal UI and through a scriptable CLI.
Your data stays in a single SQLite file on your machine.

> **Status: early development (milestone M0 of M6).** The build, dependencies and CI are in
> place; features land milestone by milestone (see [Roadmap](#roadmap)).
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
| M1 | Core types, SQLite storage, transactions CLI | |
| M2 | Bank CSV import with presets and duplicate detection | |
| M3 | Rule-based categorisation | |
| M4 | Interactive terminal UI | |
| M5 | Budgets and reports | |
| M6 | Recurring transactions, release binaries | |

## License

[MIT](LICENSE)
