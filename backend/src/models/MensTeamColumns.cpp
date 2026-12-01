#include "MensTeamColumns.h"

#include <utility>

#include "../database/Database.h"

namespace {

MensTeamColumns::Column rowToColumn(const pqxx::row& row) {
    MensTeamColumns::Column c;
    c.teamId       = row["team_id"].is_null()    ? 0 : row["team_id"].as<int>();
    c.label        = row["label"].is_null()      ? std::string{} : row["label"].c_str();
    c.shortLabel   = row["short_label"].is_null() ? c.label : std::string(row["short_label"].c_str());
    if (c.shortLabel.empty()) c.shortLabel = c.label;
    c.sortOrder    = row["sort_order"].is_null() ? 0 : row["sort_order"].as<int>();
    c.color        = row["color"].is_null()      ? std::string{} : row["color"].c_str();
    c.mutexGroup   = row["mutex_group"].is_null() ? std::string{} : row["mutex_group"].c_str();
    c.hasMaxRoster = !row["max_roster"].is_null();
    c.maxRoster    = c.hasMaxRoster ? row["max_roster"].as<int>() : 0;
    c.hasFieldSize = !row["field_size"].is_null();
    c.fieldSize    = c.hasFieldSize ? row["field_size"].as<int>() : 0;
    c.leagueId     = row["league_id"].is_null()   ? 0 : row["league_id"].as<int>();
    c.leagueName   = row["league_name"].is_null() ? std::string{} : row["league_name"].c_str();
    c.leagueRoster = row["league_roster"].is_null() ? true : row["league_roster"].as<bool>();
    c.teamPillFoldInto = row["team_pill_fold_into_id"].is_null() ? 0 : row["team_pill_fold_into_id"].as<int>();
    c.notOnRosterHome = !row["not_on_roster_home"].is_null() && row["not_on_roster_home"].as<bool>();
    c.matchdaySquad = row["matchday_squad"].is_null() ? 0 : row["matchday_squad"].as<int>();
    c.boardRow      = row["board_row"].is_null() ? 1 : row["board_row"].as<int>();
    c.regLabel      = row["reg_label"].is_null() ? std::string{} : row["reg_label"].c_str();
    c.regSubject    = row["reg_subject"].is_null() ? std::string{} : row["reg_subject"].c_str();
    c.regBody       = row["reg_body"].is_null() ? std::string{} : row["reg_body"].c_str();
    return c;
}

} // namespace

MensTeamColumns::MensTeamColumns(std::string domain)
    : db_(Database::getInstance()),
      domain_(std::move(domain)) {}

std::vector<MensTeamColumns::Column> MensTeamColumns::loadAll(bool includeInactive) {
    std::vector<Column> out;
    // Board columns live directly on teams since migration 250 folded
    // roster_columns in (label/short_label/color/board_sort_order/
    // mutex_group/max_roster/board_archived_at).  The old `domain`
    // filter is now teams.gender_category — one less thing to forget
    // in a migration. Activity gate is teams.is_active (migration
    // 262) — board_archived_at is presentation-only now, not the
    // "does this team operate" signal. includeInactive drops that gate
    // for the Teams screen's Active/Inactive pill.
    const std::string sql =
        "SELECT t.id, t.id AS team_id, COALESCE(t.label, t.name) AS label, "
        "       t.short_label, t.board_sort_order AS sort_order, "
        "       t.color, t.mutex_group, t.max_roster, t.field_size, t.league_roster, t.team_pill_fold_into_id, t.not_on_roster_home, COALESCE(t.matchday_squad_size, t.field_size + 9) AS matchday_squad, t.board_row, "
        "       l.id AS league_id, l.name AS league_name, "
        "       rt.label AS reg_label, rt.subject AS reg_subject, "
        "       CASE WHEN rt.id IS NOT NULL THEN fh_fill_form_links(rt.body, t.club_id) END AS reg_body "
        "  FROM teams t "
        "  LEFT JOIN divisions d ON d.id = t.division_id "
        "  LEFT JOIN seasons   s ON s.id = d.season_id "
        "  LEFT JOIN leagues   l ON l.id = s.league_id "
        "  LEFT JOIN message_templates rt ON rt.id = t.registration_template_id AND rt.is_active "
        " WHERE (t.gender_category = $1 OR ($1 = 'boys' AND t.gender_category = 'girls')) "
        "   AND t.board_sort_order IS NOT NULL " +
        std::string(includeInactive ? "" : "   AND t.is_active = true ") +
        " ORDER BY t.board_sort_order";
    const auto rows = db_->query(sql, {domain_});
    out.reserve(rows.size());
    for (const auto& row : rows) out.push_back(rowToColumn(row));
    return out;
}

std::optional<MensTeamColumns::Column> MensTeamColumns::findByTeamId(int teamId) {
    const auto rows = db_->query(
        "SELECT t.id, t.id AS team_id, COALESCE(t.label, t.name) AS label, "
        "       t.short_label, t.board_sort_order AS sort_order, "
        "       t.color, t.mutex_group, t.max_roster, t.field_size, t.league_roster, t.team_pill_fold_into_id, t.not_on_roster_home, COALESCE(t.matchday_squad_size, t.field_size + 9) AS matchday_squad, t.board_row, "
        "       l.id AS league_id, l.name AS league_name, "
        "       rt.label AS reg_label, rt.subject AS reg_subject, "
        "       CASE WHEN rt.id IS NOT NULL THEN fh_fill_form_links(rt.body, t.club_id) END AS reg_body "
        "  FROM teams t "
        "  LEFT JOIN divisions d ON d.id = t.division_id "
        "  LEFT JOIN seasons   s ON s.id = d.season_id "
        "  LEFT JOIN leagues   l ON l.id = s.league_id "
        "  LEFT JOIN message_templates rt ON rt.id = t.registration_template_id AND rt.is_active "
        " WHERE (t.gender_category = $1 OR ($1 = 'boys' AND t.gender_category = 'girls')) "
        "   AND t.id = $2 "
        "   AND t.board_sort_order IS NOT NULL "
        "   AND t.is_active = true",
        {domain_, std::to_string(teamId)}
    );
    if (rows.empty()) return std::nullopt;
    return rowToColumn(rows[0]);
}
