-- Map the Sparkasse "Kategorie" values onto the default categories, so imports do not create
-- parallel categories such as "Lebensmittel und Drogerie" next to "Groceries".
-- If a default category was renamed or deleted, the mapping starts out unmapped instead.
-- Further values are recorded on first import and can be mapped with `finance category map`.
-- This file stays ASCII: umlauts are written as char(228) (a-umlaut).

-- Categories the Sparkasse mapping needs that the starter set lacks. Cash moved between the
-- account and the wallet is neither income nor expense, hence kind 'transfer'.
INSERT OR IGNORE INTO categories (name, kind) VALUES
    ('Phone & Internet', 'expense'),
    ('Cash deposits',    'transfer');

INSERT INTO bank_categories (profile, name, category_id, ignored) VALUES
    ('sparkasse', 'Lebensmittel und Drogerie',
        (SELECT id FROM categories WHERE name = 'Groceries'), 0),
    ('sparkasse', 'Freizeit und Unterhaltung',
        (SELECT id FROM categories WHERE name = 'Entertainment'), 0),
    ('sparkasse', 'Einkommen',
        (SELECT id FROM categories WHERE name = 'Other income'), 0),
    ('sparkasse', 'Sonstiges',
        (SELECT id FROM categories WHERE name = 'Other'), 0),
    ('sparkasse', 'Eink' || char(228) || 'ufe',
        (SELECT id FROM categories WHERE name = 'Shopping'), 0),
    ('sparkasse', 'Telekommunikation',
        (SELECT id FROM categories WHERE name = 'Phone & Internet'), 0),
    ('sparkasse', 'Mobilit' || char(228) || 't',
        (SELECT id FROM categories WHERE name = 'Transport'), 0),
    ('sparkasse', 'Gesundheit und Wellness',
        (SELECT id FROM categories WHERE name = 'Health'), 0),
    ('sparkasse', 'Absicherung und Vorsorge',
        (SELECT id FROM categories WHERE name = 'Insurance'), 0),
    ('sparkasse', 'Steuern und Geb' || char(252) || 'hren',
        (SELECT id FROM categories WHERE name = 'Fees'), 0),
    ('sparkasse', 'Bargeld',
        (SELECT id FROM categories WHERE name = 'Cash deposits'), 0),
    ('sparkasse', 'nicht relevant', NULL, 1),
    ('sparkasse', 'nicht zugeordnet', NULL, 1);
