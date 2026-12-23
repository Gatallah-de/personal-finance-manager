-- Initial schema. Conventions: money in integer cents (negative = money out),
-- dates as ISO text 'YYYY-MM-DD', months as 'YYYY-MM', timestamps as UTC ISO 8601.

CREATE TABLE accounts (
    id         INTEGER PRIMARY KEY,
    name       TEXT    NOT NULL UNIQUE COLLATE NOCASE CHECK (name <> ''),
    iban       TEXT    NOT NULL DEFAULT '',
    currency   TEXT    NOT NULL DEFAULT 'EUR' CHECK (length(currency) = 3),
    created_at TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))
) STRICT;

CREATE TABLE categories (
    id        INTEGER PRIMARY KEY,
    name      TEXT    NOT NULL UNIQUE COLLATE NOCASE CHECK (name <> ''),
    parent_id INTEGER REFERENCES categories (id) ON DELETE SET NULL,
    kind      TEXT    NOT NULL DEFAULT 'expense' CHECK (kind IN ('expense', 'income', 'transfer'))
) STRICT;

-- One row per imported file; deleting a batch removes its transactions ("undo import").
CREATE TABLE import_batches (
    id             INTEGER PRIMARY KEY,
    account_id     INTEGER NOT NULL REFERENCES accounts (id) ON DELETE CASCADE,
    profile        TEXT    NOT NULL,
    file_name      TEXT    NOT NULL,
    file_sha256    TEXT    NOT NULL,
    imported_at    TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
    rows_total     INTEGER NOT NULL DEFAULT 0,
    rows_imported  INTEGER NOT NULL DEFAULT 0,
    rows_duplicate INTEGER NOT NULL DEFAULT 0
) STRICT;

CREATE TABLE rules (
    id               INTEGER PRIMARY KEY,
    priority         INTEGER NOT NULL DEFAULT 100,
    enabled          INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0, 1)),
    field            TEXT    NOT NULL DEFAULT 'any' CHECK (field IN ('payee', 'purpose', 'any')),
    match_type       TEXT    NOT NULL DEFAULT 'contains'
                             CHECK (match_type IN ('contains', 'equals', 'regex')),
    pattern          TEXT    NOT NULL CHECK (pattern <> ''),
    amount_min_cents INTEGER,
    amount_max_cents INTEGER,
    account_id       INTEGER REFERENCES accounts (id) ON DELETE CASCADE,
    category_id      INTEGER NOT NULL REFERENCES categories (id) ON DELETE CASCADE
) STRICT;

CREATE TABLE recurring (
    id              INTEGER PRIMARY KEY,
    name            TEXT    NOT NULL CHECK (name <> ''),
    account_id      INTEGER NOT NULL REFERENCES accounts (id) ON DELETE CASCADE,
    category_id     INTEGER REFERENCES categories (id) ON DELETE SET NULL,
    amount_cents    INTEGER NOT NULL,
    tolerance_cents INTEGER NOT NULL DEFAULT 0 CHECK (tolerance_cents >= 0),
    payee_pattern   TEXT    NOT NULL DEFAULT '',
    frequency       TEXT    NOT NULL CHECK (frequency IN ('weekly', 'monthly', 'quarterly', 'yearly')),
    anchor_date     TEXT    NOT NULL,
    next_due        TEXT    NOT NULL,
    auto_create     INTEGER NOT NULL DEFAULT 0 CHECK (auto_create IN (0, 1)),
    active          INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1))
) STRICT;

CREATE TABLE transactions (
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
                      CHECK (category_source IN ('none', 'rule', 'manual')),
    rule_id           INTEGER REFERENCES rules (id) ON DELETE SET NULL,
    recurring_id      INTEGER REFERENCES recurring (id) ON DELETE SET NULL,
    import_batch_id   INTEGER REFERENCES import_batches (id) ON DELETE CASCADE,
    fingerprint       TEXT, -- NULL for manual entries; set by imports for duplicate detection
    created_at        TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
    updated_at        TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
    UNIQUE (account_id, fingerprint),
    -- A transaction has a category exactly when it has a category source.
    CHECK ((category_id IS NULL) = (category_source = 'none'))
) STRICT;

CREATE INDEX transactions_by_date         ON transactions (booking_date);
CREATE INDEX transactions_by_account_date ON transactions (account_id, booking_date);
CREATE INDEX transactions_by_category     ON transactions (category_id);
CREATE INDEX transactions_by_rule         ON transactions (rule_id);
CREATE INDEX transactions_by_recurring    ON transactions (recurring_id);
CREATE INDEX transactions_by_import_batch ON transactions (import_batch_id);

-- Deleting a category leaves its transactions uncategorised (and keeps the CHECK above true).
CREATE TRIGGER categories_before_delete BEFORE DELETE ON categories BEGIN
    UPDATE transactions
       SET category_id = NULL, category_source = 'none', rule_id = NULL
     WHERE category_id = old.id;
END;

-- Full-text search over the free-text fields; remove_diacritics makes it ignore accents and umlauts.
CREATE VIRTUAL TABLE transactions_fts USING fts5 (
    payee, purpose, notes,
    content = 'transactions',
    content_rowid = 'id',
    tokenize = 'unicode61 remove_diacritics 2'
);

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

-- Monthly budget per category; a month uses the row with the latest valid_from <= that month.
CREATE TABLE budgets (
    id           INTEGER PRIMARY KEY,
    category_id  INTEGER NOT NULL REFERENCES categories (id) ON DELETE CASCADE,
    amount_cents INTEGER NOT NULL CHECK (amount_cents > 0),
    valid_from   TEXT    NOT NULL CHECK (valid_from GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]'),
    UNIQUE (category_id, valid_from)
) STRICT;

CREATE TABLE settings (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
) STRICT, WITHOUT ROWID;
