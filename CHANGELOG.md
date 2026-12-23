# Changelog

## 1.0.0 (2026-12)

First release of the rewrite (the original console app is at tag `v0.1-legacy`).

- Accounts and transactions in a local SQLite database, money as integer cents; add, edit,
  delete, filter and full-text search.
- Bank CSV import with configurable profiles and presets (Sparkasse CSV-CAMT V2 verified; ING
  and DKB unverified), encoding detection, duplicate detection and undo.
- Rule-based categorisation that re-categorises immediately, with bank category mappings and
  transfers between your own accounts recognised.
- Cleaned payee names (PayPal, "sagt Danke", legal forms) with the original kept.
- Monthly budgets with warnings at 80 % and 100 %; reports: month overview, top categories,
  12-month trend, as tables with bar charts or CSV.
- Recurring payments: detection from bookings, linking, upcoming and missed payments, and
  automatic booking that an imported booking later replaces.
- Interactive terminal UI with five tabs; scriptable CLI.
- German number format by default (`number-format`: de, en, plain).
- Release binaries for Windows and Linux built by CI.
