# Terminal UI: manual test checklist

The view-models (`src/tui/models.*`) and the key handling (`make_app`, driven with synthetic
events) are covered by `tests/unit/test_tui.cpp`. What automated tests cannot cover is a real
terminal: drawing, resizing, colours and key codes of a particular terminal. Run through this
list before a release, on Windows Terminal (PowerShell or cmd) and on a Linux terminal.

Use a scratch database, never your real one:

```bash
finance --db scratch.db account add Girokonto --iban "DE89 3704 0044 0532 0130 00"
finance --db scratch.db
```

To look at the screens without a terminal: `finance_tests "[.screens]" -s`.

## Start and frame

- [ ] `finance --db scratch.db` opens full screen; the header shows the version and five tabs.
- [ ] `q` quits and restores the terminal (prompt and scrollback intact).
- [ ] Resizing the window redraws without artefacts; the list keeps the selection visible.
- [ ] `finance --db scratch.db | cat` prints a one-line hint instead of starting the UI.

## Import (tab 2 / F2)

- [ ] Drag `tests/fixtures/csv/sparkasse_2026-12.csv` into the File field (quotes are fine),
      Enter: the preview lists 11 rows, 9 new, 1 pending, 1 with amount 0.
- [ ] Nothing appears on tab 1 before Import is pressed.
- [ ] Import: the summary says "Imported as #1"; "Show transactions" switches to tab 1.
- [ ] Previewing the same file again: 0 new, "imported before" note.
- [ ] A non-existent path shows a red error in the status line.

## Transactions (tab 1 / F1)

- [ ] Arrows, PgUp/PgDn, Home/End move the selection; the list scrolls.
- [ ] Income is green, uncategorised expenses are yellow.
- [ ] `/` jumps to the search field; typing filters immediately; Tab leaves the field.
- [ ] The account and category dropdowns filter the list; `u` toggles "Uncategorised".
- [ ] Month `2026-12` filters; an invalid month shows an error.
- [ ] `c`, type `din`, Enter: the transaction gets "Dining out"; the selection stays.
- [ ] `a` hands it back to automatic categorisation (bank category again).
- [ ] `e` / Enter opens the edit dialog with the values filled in; change the payee, Save.
- [ ] `n` opens an empty dialog with today's date; an invalid amount shows an error and keeps
      the dialog open; Esc closes without saving.
- [ ] `d` asks before deleting; "Keep" and Esc cancel.

## Rules (tab 3 / F3)

- [ ] On an empty rules tab, `n` opens the form.
- [ ] Pattern `miete`, Category Rent, Look in purpose: Preview reports 1 transaction; Save.
- [ ] The rule appears with 1 use; on tab 1 the rent row shows Rent.
- [ ] Space disables the rule (dimmed); the rent row loses its category; Space again restores.
- [ ] An invalid regex (`(` with match regex) shows an error in the form.
- [ ] `d` deletes after confirmation.

## Reports (tab 4 / F4)

- [ ] After importing the December fixture, Left/Right reach December 2026: income, spending
      and net are shown against November, spending by category as red bars.
- [ ] `b` opens the budget dialog with a category preselected; 30 saves it and the budget bar
      turns red (exceeded) or yellow (80 % or more).
- [ ] `b`, Remove budget: the budget disappears.
- [ ] The 12-month trend highlights the shown month.
- [ ] `finance --db scratch.db config set number-format en`, restart: amounts show `1,234.56`.

## Recurring (tab 5 / F5)

- [ ] With a few months of bookings (e.g. `finance --db scratch.db tx add` of the same payee
      on the same day of four months), the payee appears as a cyan suggestion; `a` adds it,
      and it moves to the list with its bookings counted.
- [ ] `n`: add "Test", amount `-5`, start today, tick "book automatically", Save; it appears
      under "Next 30 days".
- [ ] Quit and start again: tab 1 shows a "Test" booking for today (booked at start), and
      tab 5 shows its next due date one month later.
- [ ] Space pauses (dimmed) and resumes; `d` deletes after confirmation; the bookings stay.

## Help

- [ ] `?` shows the key list; Esc closes it.
