#include <finance/storage/category_repository.hpp>

namespace finance::storage {

namespace {

constexpr std::string_view kColumns = "id, name, kind, parent_id";

core::Category read_category(const Statement& row) {
    const auto kind = core::parse_category_kind(row.column_text(2));
    if (!kind) {
        throw DatabaseError("invalid category kind in database: " + row.column_text(2), 0);
    }
    return core::Category{row.column_int64(0), row.column_text(1), *kind,
                          row.column_optional_int64(3)};
}

} // namespace

core::Id CategoryRepository::insert(const core::Category& category) {
    auto statement = db_.prepare("INSERT INTO categories (name, kind, parent_id) VALUES (?, ?, ?)");
    statement.bind(1, category.name)
        .bind(2, core::to_string(category.kind))
        .bind(3, category.parent_id)
        .run();
    return db_.last_insert_rowid();
}

void CategoryRepository::remove(core::Id id) {
    db_.prepare("DELETE FROM categories WHERE id = ?").bind(1, id).run();
}

std::vector<core::Category> CategoryRepository::list() {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM categories ORDER BY kind, name");
    std::vector<core::Category> categories;
    while (statement.step()) {
        categories.push_back(read_category(statement));
    }
    return categories;
}

std::optional<core::Category> CategoryRepository::find(core::Id id) {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM categories WHERE id = ?");
    statement.bind(1, id);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_category(statement);
}

std::optional<core::Category> CategoryRepository::find_by_name(std::string_view name) {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM categories WHERE name = ?");
    statement.bind(1, name);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_category(statement);
}

std::map<core::Id, std::int64_t> CategoryRepository::transaction_counts() {
    auto statement =
        db_.prepare("SELECT category_id, COUNT(*) FROM transactions WHERE category_id IS NOT NULL "
                    "GROUP BY category_id");
    std::map<core::Id, std::int64_t> counts;
    while (statement.step()) {
        counts[statement.column_int64(0)] = statement.column_int64(1);
    }
    return counts;
}

} // namespace finance::storage
