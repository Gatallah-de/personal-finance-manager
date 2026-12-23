# finance: personal finance manager

[![CI](https://github.com/Gatallah-de/personal-finance-manager/actions/workflows/ci.yml/badge.svg)](https://github.com/Gatallah-de/personal-finance-manager/actions/workflows/ci.yml)

A local-first personal finance tool for the terminal, written in C++20. It imports bank CSV
exports, categorises transactions with editable rules, tracks monthly budgets and recurring
payments, and shows reports both in an interactive terminal UI and through a scriptable CLI.
Your data stays in a single SQLite file on your machine.

> **Status: early development (milestone M5 of M6).** Accounts, transactions, bank CSV
> import, categorisation rules, the interactive terminal UI, budgets and reports work;
> recurring payments follow in M6 (see [Roadmap](#roadmap)).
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

### Terminal UI

Run `finance` without arguments (or `finance tui`) in a terminal:

- **1 Transactions:** search as you type, filter by account, category or month, `c` to
  assign a category, `a` to let rules decide again, `e`/Enter to edit, `n` new, `d` delete.
  Income is green, uncategorised expenses are yellow.
- **2 Import:** pick a CSV (dragging the file into the terminal works), preview what would be
  imported, then confirm.
- **3 Rules:** add, edit, enable/disable and delete rules, with a preview of how many
  transactions would change.
- **4 Reports:** the month's income, spending and net against the month before, spending by
  category and budgets as bars, and a 12-month trend. Left/Right (or `[` `]`) change the month,
  `b` sets or removes a budget from the shown month on.

`?` shows all keys, `q` quits. Use Windows Terminal, PowerShell or cmd on Windows; in Git Bash
(mintty) start it as `winpty finance`, because mintty is not a console. When the output is not a
terminal (`finance | cat`, scripts), `finance` prints a hint instead.

### Command line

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

### Importing bank exports

```bash
finance config set own-names "Max Mustermann"   # transfers to yourself are not income/expense
finance import Umsaetze.csv --dry-run -v        # preview every row, save nothing
finance import Umsaetze.csv                     # format and account are detected
finance import list
finance import undo                             # removes the latest import again
finance category mappings                       # bank categories -> your categories
finance category map sparkasse "Wohnen" Rent    # also re-categorises earlier imports
```

- **Duplicates:** importing the same or an overlapping export again adds nothing. Two genuine
  identical purchases on the same day are both kept. Pending ("vorgemerkt") rows are skipped
  until they are booked; zero-amount statement rows are skipped.
- **Account:** chosen by the IBAN in the file, or the only account; otherwise use `--account`.
  A file whose IBAN differs from the chosen account's is refused.
- **Categories:** the bank's own category (Sparkasse "Kategorie") is mapped onto your
  categories, so no duplicates like "Groceries" next to "Lebensmittel und Drogerie" appear.
  Unknown bank categories are listed after the import; map them once and they apply to past
  and future imports. A category you set by hand is never overwritten. Built-in Sparkasse
  mapping: Lebensmittel und Drogerie → Groceries, Freizeit und Unterhaltung → Entertainment,
  Einkäufe → Shopping, Telekommunikation → Phone & Internet, Mobilität → Transport,
  Gesundheit und Wellness → Health, Absicherung und Vorsorge → Insurance, Steuern und
  Gebühren → Fees, Einkommen → Other income, Sonstiges → Other, Bargeld → Cash deposits (a
  transfer, neither income nor expense); "nicht relevant" and "nicht zugeordnet" stay
  uncategorised. Your own rules take precedence over bank categories.
- **PayPal:** for Sparkasse PayPal debits the real merchant ("Ihr Einkauf bei Spotify AB")
  becomes the payee.
- **Encoding:** UTF-8 and Windows-1252 are detected automatically.
- **Payee names:** lists show a cleaned name: PayPal entities become "PayPal", a trailing
  "sagt vielen Dank 123456" is dropped and legal forms are shortened ("dm-drogerie markt
  GmbH + Co. KG" becomes "dm-drogerie markt"). The payee is stored as the bank wrote it:
  `tx show` displays both, and rules, search and CSV export use the original.

| Profile | Bank / format | Status |
|---|---|---|
| `sparkasse` | Sparkasse, CSV-CAMT V2 | verified against a real export |
| `ing` | ING Deutschland, Umsatzanzeige | **unverified**: built from public documentation |
| `dkb` | DKB, new banking (since 2023) | **unverified**: built from public documentation |

If you use ING or DKB, please check a `--dry-run` import and open an issue if columns are
wrong. Other banks: define a profile by header names, e.g.

```bash
finance import profile add mybank --delimiter , --decimal . --thousands "" \
    --date-format %Y-%m-%d --col-date Date --col-amount Amount --col-payee Name --col-purpose Memo
finance import profile show mybank
```

### Categorisation rules

```bash
finance rule suggest                              # frequent payees still uncategorised
finance rule test miete --field purpose           # preview matches, saves nothing
finance rule add miete Rent --field purpose       # applies to past and future transactions
finance rule add REWE Groceries
finance rule add "^(aral|shell|esso)" Transport --match regex
finance rule add amazon Shopping --max=-100 --priority 10   # spending of 100 or more
finance rule list                                 # in evaluation order, with usage counts
finance rule edit 3 --category "Dining out" --dry-run -v
finance rule delete 3
finance tx edit 42 --auto                         # undo a manual category: rules decide again
```

- **Matching:** `contains` (default), `equals` or `regex`, on the payee, the purpose or either
  (`--field any`, default). Case, umlaut case and extra spaces are ignored. Amounts are signed
  and inclusive: `--max=-100` means spending of 100 or more, `--min=0` means incoming only.
  `--account` restricts a rule to one account.
- **Order:** rules are tried by `--priority` (lower first, default 100), then by id; the first
  match wins.
- **Precedence:** a category you set by hand is never changed. Otherwise: transfer between
  your own accounts > your rules > the bank's category > uncategorised.
- **Always current:** adding, editing or deleting a rule immediately re-categorises every
  transaction that was not categorised by hand (`--dry-run -v` shows the effect first), and
  new imports and `tx add` use the rules. After changing `own-names`, run `finance rule apply`.

### Budgets and reports

```bash
finance budget set Groceries 400                 # per month, from this month on
finance budget set Groceries 350 --from 2027-01  # a change keeps earlier months as they were
finance budget list --month 2026-12              # budget, spent, left, % used
finance report --month 2026-12                   # month overview
finance report top --year 2026 --limit 5         # categories with the most spending
finance report trend --to 2026-12                # 12 months of income, spending and net
finance report --month 2026-12 --format csv > december.csv
```

- **Warnings:** `import` and `tx add` print a warning when a budget reaches 80 % and when it is
  exceeded (100 %).
- **What counts:** income and expense categories count as income and spending; a refund in an
  expense category reduces its spending. Transfer categories (transfers between your own
  accounts, cash deposits) are left out and shown separately. Uncategorised transactions count
  by their sign.
- **Currencies:** reports cover one currency; with accounts in several, choose one with
  `--currency`. `--account` limits a report to one account.
- Every report and `budget list` take `--format csv`; CSV always uses plain numbers
  (`-1234.56`).

### Number format

Amounts are shown in German format (`-1.234,56`) by default. Change it with
`finance config set number-format en` (`-1,234.56`) or `plain` (`-1234.56`).

Amounts may be typed as `12.50`, `12,50` or `1.234,56` whatever the display format; ambiguous
input such as `1.234` is rejected instead of guessed. Run `finance <command> --help` for all options.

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
| M2 | Bank CSV import with presets and duplicate detection | ✅ |
| M3 | Rule-based categorisation | ✅ |
| M4 | Interactive terminal UI | ✅ |
| M5 | Budgets and reports | ✅ |
| M6 | Recurring transactions, release binaries | |

## License

[MIT](LICENSE)
