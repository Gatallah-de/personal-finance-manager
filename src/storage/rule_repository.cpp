#include <finance/storage/rule_repository.hpp>

#include <string>

namespace finance::storage {

namespace {

constexpr std::string_view kColumns = "id, priority, enabled, field, match_type, pattern, "
                                      "amount_min_cents, amount_max_cents, account_id, "
                                      "category_id";

std::optional<core::Money> optional_money(const std::optional<std::int64_t>& cents) {
    if (!cents) {
        return std::nullopt;
    }
    return core::Money::from_cents(*cents);
}

std::optional<std::int64_t> optional_cents(const std::optional<core::Money>& money) {
    if (!money) {
        return std::nullopt;
    }
    return money->cents();
}

core::Rule read_rule(const Statement& row) {
    core::Rule rule;
    rule.id = row.column_int64(0);
    rule.priority = static_cast<int>(row.column_int64(1));
    rule.enabled = row.column_int64(2) != 0;
    const auto field = core::parse_rule_field(row.column_text(3));
    const auto match = core::parse_match_type(row.column_text(4));
    if (!field || !match) {
        throw DatabaseError("invalid rule in database: id " + std::to_string(rule.id), 0);
    }
    rule.field = *field;
    rule.match = *match;
    rule.pattern = row.column_text(5);
    rule.min_amount = optional_money(row.column_optional_int64(6));
    rule.max_amount = optional_money(row.column_optional_int64(7));
    rule.account_id = row.column_optional_int64(8);
    rule.category_id = row.column_int64(9);
    return rule;
}

// Binds the 9 data columns (everything except id) starting at parameter 1.
void bind_fields(Statement& statement, const core::Rule& rule) {
    statement.bind(1, static_cast<std::int64_t>(rule.priority))
        .bind(2, static_cast<std::int64_t>(rule.enabled ? 1 : 0))
        .bind(3, core::to_string(rule.field))
        .bind(4, core::to_string(rule.match))
        .bind(5, rule.pattern)
        .bind(6, optional_cents(rule.min_amount))
        .bind(7, optional_cents(rule.max_amount))
        .bind(8, rule.account_id)
        .bind(9, rule.category_id);
}

} // namespace

core::Id RuleRepository::insert(const core::Rule& rule) {
    auto statement = db_.prepare(R"sql(
        INSERT INTO rules (priority, enabled, field, match_type, pattern, amount_min_cents,
                           amount_max_cents, account_id, category_id)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?))sql");
    bind_fields(statement, rule);
    statement.run();
    return db_.last_insert_rowid();
}

void RuleRepository::update(const core::Rule& rule) {
    auto statement = db_.prepare(R"sql(
        UPDATE rules
           SET priority = ?, enabled = ?, field = ?, match_type = ?, pattern = ?,
               amount_min_cents = ?, amount_max_cents = ?, account_id = ?, category_id = ?
         WHERE id = ?)sql");
    bind_fields(statement, rule);
    statement.bind(10, rule.id);
    statement.run();
}

void RuleRepository::remove(core::Id id) {
    db_.prepare("DELETE FROM rules WHERE id = ?").bind(1, id).run();
}

std::optional<core::Rule> RuleRepository::find(core::Id id) {
    auto statement = db_.prepare("SELECT " + std::string(kColumns) + " FROM rules WHERE id = ?");
    statement.bind(1, id);
    if (!statement.step()) {
        return std::nullopt;
    }
    return read_rule(statement);
}

std::vector<core::Rule> RuleRepository::list() {
    auto statement =
        db_.prepare("SELECT " + std::string(kColumns) + " FROM rules ORDER BY priority, id");
    std::vector<core::Rule> rules;
    while (statement.step()) {
        rules.push_back(read_rule(statement));
    }
    return rules;
}

std::map<core::Id, std::int64_t> RuleRepository::usage_counts() {
    auto statement = db_.prepare("SELECT rule_id, count(*) FROM transactions "
                                 "WHERE rule_id IS NOT NULL GROUP BY rule_id");
    std::map<core::Id, std::int64_t> counts;
    while (statement.step()) {
        counts[statement.column_int64(0)] = statement.column_int64(1);
    }
    return counts;
}

} // namespace finance::storage
