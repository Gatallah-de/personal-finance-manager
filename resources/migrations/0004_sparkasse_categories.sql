-- Map the Sparkasse "Kategorie" values seen so far onto the default categories, so imports do
-- not create parallel categories such as "Lebensmittel und Drogerie" next to "Groceries".
-- If a default category was renamed or deleted, the mapping starts out unmapped instead.
-- Further values are recorded on first import and can be mapped with `finance category map`.

INSERT INTO bank_categories (profile, name, category_id, ignored) VALUES
    ('sparkasse', 'Lebensmittel und Drogerie',
        (SELECT id FROM categories WHERE name = 'Groceries'), 0),
    ('sparkasse', 'Freizeit und Unterhaltung',
        (SELECT id FROM categories WHERE name = 'Entertainment'), 0),
    ('sparkasse', 'Einkommen',
        (SELECT id FROM categories WHERE name = 'Salary'), 0),
    ('sparkasse', 'Sonstiges',
        (SELECT id FROM categories WHERE name = 'Other'), 0),
    ('sparkasse', 'nicht relevant', NULL, 1);
