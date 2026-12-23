-- Bank CSV import.
--
-- 1. transactions gains bank_category and booking_text, and category_source gains 'import'
--    (a category taken from the bank's own categorisation). SQLite cannot change a CHECK
--    constraint in place, so the table is rebuilt (https://sqlite.org/lang_altertable.html,
--    "Making Other Kinds Of Table Schema Changes"). Ids are preserved, so the external-content
--    FTS index stays valid. Triggers that mention the table are dropped first and recreated.

DROP TRIGGER categories_before_delete;

CREATE TABLE transactions_new (
    id                INTEGER PRIMARY KEY,
    account_id        INTEGER NOT NULL REFERENCES accounts (id) ON DELETE RESTRICT,
    booking_date      TEXT    NOT NULL
                      CHECK (booking_date GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'),
    value_date        TEXT
                      CHECK (value_date IS NULL OR
                             value_date GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'),
    amount_cents      INTEGER NOT NULL,
    payee             TEXT    NOT NULL DEFAULT '',
    purpose           TEXT    NOT NULL DEFAULT '',
    counterparty_iban TEXT    NOT NULL DEFAULT '',
    notes             TEXT    NOT NULL DEFAULT '',
    category_id       INTEGER REFERENCES categories (id) ON DELETE SET NULL,
    category_source   TEXT    NOT NULL DEFAULT 'none'
                      CHECK (category_source IN ('none', 'rule', 'manual', 'import')),
    bank_category     TEXT    NOT NULL DEFAULT '',
    booking_text      TEXT    NOT NULL DEFAULT '',
    rule_id           INTEGER REFERENCES rules (id) ON DELETE SET NULL,
    recurring_id      INTEGER REFERENCES recurring (id) ON DELETE SET NULL,
    import_batch_id   INTEGER REFERENCES import_batches (id) ON DELETE CASCADE,
    fingerprint       TEXT,
    created_at        TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
    updated_at        TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
    UNIQUE (account_id, fingerprint),
    CHECK ((category_id IS NULL) = (category_source = 'none'))
) STRICT;

INSERT INTO transactions_new (id, account_id, booking_date, value_date, amount_cents, payee,
                              purpose, counterparty_iban, notes, category_id, category_source,
                              rule_id, recurring_id, import_batch_id, fingerprint, created_at,
                              updated_at)
SELECT id, account_id, booking_date, value_date, amount_cents, payee, purpose,
       counterparty_iban, notes, category_id, category_source, rule_id, recurring_id,
       import_batch_id, fingerprint, created_at, updated_at
  FROM transactions;

DROP TABLE transactions; -- also drops its indexes and the FTS sync triggers
ALTER TABLE transactions_new RENAME TO transactions;

CREATE INDEX transactions_by_date         ON transactions (booking_date);
CREATE INDEX transactions_by_account_date ON transactions (account_id, booking_date);
CREATE INDEX transactions_by_category     ON transactions (category_id);
CREATE INDEX transactions_by_rule         ON transactions (rule_id);
CREATE INDEX transactions_by_recurring    ON transactions (recurring_id);
CREATE INDEX transactions_by_import_batch ON transactions (import_batch_id);
CREATE INDEX transactions_by_bank_category ON transactions (bank_category);

CREATE TRIGGER categories_before_delete BEFORE DELETE ON categories BEGIN
    UPDATE transactions
       SET category_id = NULL, category_source = 'none', rule_id = NULL
     WHERE category_id = old.id;
END;

CREATE TRIGGER transactions_fts_insert AFTER INSERT ON transactions BEGIN
    INSERT INTO transactions_fts (rowid, payee, purpose, notes)
    VALUES (new.id, new.payee, new.purpose, new.notes);
END;

CREATE TRIGGER transactions_fts_delete AFTER DELETE ON transactions BEGIN
    INSERT INTO transactions_fts (transactions_fts, rowid, payee, purpose, notes)
    VALUES ('delete', old.id, old.payee, old.purpose, old.notes);
END;

CREATE TRIGGER transactions_fts_update AFTER UPDATE OF payee, purpose, notes ON transactions BEGIN
    INSERT INTO transactions_fts (transactions_fts, rowid, payee, purpose, notes)
    VALUES ('delete', old.id, old.payee, old.purpose, old.notes);
    INSERT INTO transactions_fts (rowid, payee, purpose, notes)
    VALUES (new.id, new.payee, new.purpose, new.notes);
END;

-- 2. User-defined import profiles. The built-in presets live in the program, so fixes to
--    them ship with upgrades; names here must not clash with them (checked by the program).
CREATE TABLE import_profiles (
    name              TEXT PRIMARY KEY COLLATE NOCASE CHECK (name <> ''),
    label             TEXT NOT NULL DEFAULT '',
    delimiter         TEXT NOT NULL DEFAULT ';' CHECK (length(delimiter) = 1),
    quote             TEXT NOT NULL DEFAULT '"' CHECK (length(quote) <= 1),
    encoding          TEXT NOT NULL DEFAULT 'auto'
                      CHECK (encoding IN ('auto', 'utf-8', 'windows-1252')),
    date_format       TEXT NOT NULL DEFAULT '%d.%m.%Y',
    decimal_sep       TEXT NOT NULL DEFAULT ',' CHECK (length(decimal_sep) = 1),
    thousands_sep     TEXT NOT NULL DEFAULT '.' CHECK (length(thousands_sep) <= 1),
    col_booking_date  TEXT NOT NULL,
    col_value_date    TEXT NOT NULL DEFAULT '',
    col_amount        TEXT NOT NULL DEFAULT '',
    col_debit         TEXT NOT NULL DEFAULT '',
    col_credit        TEXT NOT NULL DEFAULT '',
    col_payee         TEXT NOT NULL DEFAULT '',
    col_payee_incoming TEXT NOT NULL DEFAULT '',
    col_purpose       TEXT NOT NULL DEFAULT '',
    col_counterparty_iban TEXT NOT NULL DEFAULT '',
    col_own_iban      TEXT NOT NULL DEFAULT '',
    col_bank_category TEXT NOT NULL DEFAULT '',
    col_booking_text  TEXT NOT NULL DEFAULT '',
    col_status        TEXT NOT NULL DEFAULT '',
    pending_marker    TEXT NOT NULL DEFAULT ''
) STRICT, WITHOUT ROWID;

-- 3. How a bank's own category names map onto ours, per profile (e.g. Sparkasse's
--    "Lebensmittel und Drogerie" -> Groceries). Names seen during import but not yet mapped
--    are recorded with category_id NULL and ignored = 0 so they can be listed and mapped;
--    ignored = 1 means "deliberately leave uncategorised".
CREATE TABLE bank_categories (
    profile     TEXT    NOT NULL COLLATE NOCASE,
    name        TEXT    NOT NULL COLLATE NOCASE,
    category_id INTEGER REFERENCES categories (id) ON DELETE SET NULL,
    ignored     INTEGER NOT NULL DEFAULT 0 CHECK (ignored IN (0, 1)),
    PRIMARY KEY (profile, name),
    CHECK (NOT (ignored = 1 AND category_id IS NOT NULL))
) STRICT, WITHOUT ROWID;
