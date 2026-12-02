#include "PyramidController.h"
#include "../models/PyramidForecast.h"

#include <algorithm>
#include <iostream>
#include <map>

#include "../database/Database.h"
#include "../services/PyramidSync.h"
#include "../third_party/json.hpp"

using json = nlohmann::json;

namespace {
std::string str(const pqxx::row& r, const char* c) { return r[c].is_null() ? std::string{} : std::string(r[c].c_str()); }
json strOrNull(const pqxx::row& r, const char* c) { return r[c].is_null() ? json(nullptr) : json(std::string(r[c].c_str())); }
json intOrNull(const pqxx::row& r, const char* c) { return r[c].is_null() ? json(nullptr) : json(r[c].as<int>()); }
int num(const pqxx::row& r, const char* c) { return r[c].is_null() ? 0 : r[c].as<int>(); }
Response jsonOut(HttpStatus s, const json& body) { Response r(s, body.dump()); r.setHeader("Content-Type", "application/json"); return r; }
Response jsonError(HttpStatus s, const std::string& message) { return jsonOut(s, {{"error", message}}); }

// The root and everything under it, its live tables and teams.
constexpr const char* kTreeCte = R"SQL(
    WITH RECURSIVE tr AS (
        SELECT c.* FROM pyramid_competitions c WHERE c.slug = $1 AND c.is_active
        UNION ALL
        SELECT c.* FROM pyramid_competitions c JOIN tr ON c.parent_id = tr.id WHERE c.is_active),
    -- A table counts toward the totals unless its source says not, and
    -- never when it hangs straight off the root league (APSL's cups).
    td AS (
        SELECT d.*, (d.counts AND tr.kind <> 'league') AS counted
          FROM pyramid_divisions d JOIN tr ON tr.id = d.competition_id
         WHERE d.removed_at IS NULL),
    tt AS (
        SELECT t.*, td.competition_id, td.counted
          FROM pyramid_teams t JOIN td ON td.id = t.division_id
         WHERE t.removed_at IS NULL)
)SQL";

constexpr const char* kCompetitionsSql = R"SQL(
    SELECT tr.id, tr.parent_id, tr.kind, tr.tier, tr.name, tr.short_name, tr.region,
           tr.website_url, tr.standings_url, o.logo_url, tr.lat, tr.lon, tr.color,
           (SELECT string_agg(s.state_code, ',' ORDER BY s.state_code)
              FROM pyramid_competition_states s WHERE s.competition_id = tr.id) AS states,
           ps.system, ps.last_fetch_ok,
           to_char(ps.last_fetched_at AT TIME ZONE 'America/New_York', 'Dy FMMM/FMDD FMHH12:MI AM') AS read_at,
           to_char(ps.last_ok_at AT TIME ZONE 'America/New_York', 'Dy FMMM/FMDD FMHH12:MI AM') AS ok_at,
           ps.last_fetch_note
      FROM tr
      -- The crest is the league's organization's (organizations.logo_url,
      -- the same column LeagueCrest reads).
      LEFT JOIN leagues lg ON lg.id = tr.league_id
      LEFT JOIN organizations o ON o.id = lg.organization_id
      LEFT JOIN LATERAL (SELECT * FROM pyramid_sources s WHERE s.competition_id = tr.id AND s.is_active
                          ORDER BY s.id LIMIT 1) ps ON true
     ORDER BY tr.tier, tr.sort_order, tr.name)SQL";

constexpr const char* kTablesSql = R"SQL(
    SELECT td.competition_id, td.id AS division_id, td.name AS division, td.counted,
           tt.id AS team_id, tt.position, tt.name, pc.name AS club, pc.id AS club_id,
           tt.played, tt.wins, tt.draws, tt.losses,
           tt.goals_for, tt.goals_against, tt.goal_diff, tt.points
      FROM td
      JOIN tt ON tt.division_id = td.id
      JOIN pyramid_clubs pc ON pc.id = tt.pyramid_club_id
     ORDER BY td.competition_id, td.sort_order, td.name, tt.position NULLS LAST, tt.points DESC, tt.name)SQL";

// A table's EFFECTIVE zones (mig 828: default rules for every table, a
// table's own override rows, the source's marks for what the rules don't
// decide), what the kind means (pyramid_zone_kinds) and where its teams go
// (pyramid_zone_moves).
constexpr const char* kZonesSql = R"SQL(
    SELECT z.division_id, z.kind, z.from_pos, z.to_pos, z.label, z.origin, k.color, k.moves,
           (SELECT string_agg(coalesce(tc.short_name || ' · ' || td2.name, cc.short_name, cc.name), ', '
                              ORDER BY coalesce(tc.short_name, cc.short_name), td2.name)
              FROM pyramid_zone_moves m
              LEFT JOIN pyramid_divisions td2 ON td2.id = m.to_division_id
              LEFT JOIN pyramid_competitions tc ON tc.id = td2.competition_id
              LEFT JOIN pyramid_competitions cc ON cc.id = m.to_competition_id
             WHERE m.division_id = z.division_id AND m.kind = z.kind AND m.from_pos = z.from_pos) AS targets
      FROM pyramid_zones_effective z
      JOIN td ON td.id = z.division_id
      JOIN pyramid_zone_kinds k ON k.code = z.kind
     ORDER BY z.division_id, z.from_pos)SQL";

// Links resolved to live tables: source + table name → the table row.
// One row carries both directions (promotes up, relegates down).
constexpr const char* kLinksSql = R"SQL(
    SELECT l.id, ld.id AS lower_division, ud.id AS upper_division, l.upper_competition_id,
           l.promotes, l.relegates, array_to_string(o.team_ids, ',') AS outlier_teams, o.majority
      FROM pyramid_links l
      JOIN td ld ON ld.source_id = l.lower_source_id AND ld.name = l.lower_division
      LEFT JOIN td ud ON ud.source_id = l.upper_source_id AND ud.name = l.upper_division
      LEFT JOIN pyramid_link_outliers o ON o.link_id = l.id   -- mig 1238
     WHERE l.upper_competition_id IS NOT NULL OR ud.id IS NOT NULL
     ORDER BY l.id)SQL";

// A table's own override rows (mig 828) — what the ✏️ editor opens on.
constexpr const char* kOverridesSql = R"SQL(
    SELECT td.id AS division_id, r.direction, r.kind, r.from_pos, r.to_pos,
           to_char(r.expires_on, 'FMMM/FMDD/YYYY') AS until
      FROM pyramid_zone_rules r JOIN td ON td.source_id = r.source_id AND td.name = r.division
     WHERE r.expires_on IS NULL OR r.expires_on >= current_date
     ORDER BY td.id, r.direction, r.from_pos NULLS FIRST)SQL";

// Replace one table's override rows for one direction, atomically: the
// delete and the insert are one statement.  An empty list = back to the
// defaults; [{kind: null}] = "none that way".  The new rows keep the
// replaced rows' expires_on (mig 836: a this-season-only exception stays
// this-season-only when edited).
constexpr const char* kReplaceOverridesSql = R"SQL(
    WITH d AS (SELECT source_id, name FROM pyramid_divisions WHERE id = $1::int AND removed_at IS NULL),
    del AS (DELETE FROM pyramid_zone_rules r USING d
             WHERE r.source_id = d.source_id AND r.division = d.name AND r.direction = $2
            RETURNING r.expires_on)
    INSERT INTO pyramid_zone_rules (source_id, division, direction, kind, from_pos, to_pos, expires_on, note)
    SELECT d.source_id, d.name, $2, x.kind, x.f, x.t, (SELECT max(expires_on) FROM del), $4
      FROM d, jsonb_to_recordset($3::jsonb) AS x(kind text, f int, t int))SQL";

// Every club playing in the tree and the tables it has a team in.
constexpr const char* kClubsSql = R"SQL(
    SELECT pc.id, pc.name, string_agg(DISTINCT tt.division_id::text, ',') AS divisions
      FROM tt JOIN pyramid_clubs pc ON pc.id = tt.pyramid_club_id
     GROUP BY pc.id
     ORDER BY pc.name)SQL";

// Where each team plays (mig 855): its ground — the venue of most of the
// games it hosts — when the feed names one.
constexpr const char* kPlacesSql = R"SQL(
    SELECT tt.id AS team_id, tt.pyramid_club_id AS club_id, tt.division_id, tt.name,
           v.name AS venue_name, v.address, v.lat, v.lon
      FROM tt JOIN pyramid_venues v ON v.id = tt.venue_id
     ORDER BY tt.id)SQL";

// Each league's seasons (mig 847, Growth by season): sides per competition
// (distinct clubs), and distinct clubs outside the root league's own tables
// (the APSL cups re-list conference clubs).  A former conference (inactive
// row, e.g. Northeast) comes with its name.
constexpr const char* kSeasonsSql = R"SQL(
    SELECT ps.id, ps.source_id, src.competition_id AS league_id, ps.name, ps.is_current, ps.games,
           -- A competition's size that season = its DISTINCT clubs: a
           -- conference played Fall + Spring lists the same sides twice.
           (SELECT json_agg(json_build_object('competition_id', x.cid, 'teams', x.teams, 'kind', x.kind,
                                              'active', x.is_active, 'name', x.short))
              FROM (SELECT sd.competition_id AS cid, c.kind, c.is_active, coalesce(c.short_name, c.name) AS short,
                           count(DISTINCT k)::int AS teams
                      FROM pyramid_season_divisions sd
                      JOIN pyramid_competitions c ON c.id = sd.competition_id
                      CROSS JOIN LATERAL unnest(sd.club_keys) AS k
                     WHERE sd.season_id = ps.id
                     GROUP BY 1, 2, 3, 4) x)::text AS by_comp,
           (SELECT count(DISTINCT k)
              FROM pyramid_season_divisions sd
              JOIN pyramid_competitions c ON c.id = sd.competition_id
              CROSS JOIN LATERAL unnest(sd.club_keys) AS k
             WHERE sd.season_id = ps.id AND c.kind <> 'league') AS clubs,
           -- Teams = team entries (a club's first team, reserves, …), the
           -- same rule outside the root league's own tables.
           (SELECT coalesce(sum(sd.teams), 0)::int
              FROM pyramid_season_divisions sd
              JOIN pyramid_competitions c ON c.id = sd.competition_id
             WHERE sd.season_id = ps.id AND c.kind <> 'league') AS teams
      FROM pyramid_seasons ps
      JOIN pyramid_sources src ON src.id = ps.source_id
      JOIN tr ON tr.id = src.competition_id
     ORDER BY src.competition_id, ps.name)SQL";

// Leagues: APSL + its affiliates, one per league row (CASA Select's four
// regions are one league).
constexpr const char* kTotalsSql = R"SQL(
    SELECT (SELECT count(DISTINCT coalesce(tr.league_id, -tr.id)) FROM tr
             WHERE tr.kind IN ('league', 'affiliate'))                                  AS leagues,
           (SELECT count(DISTINCT pyramid_club_id) FROM tt WHERE counted)               AS clubs,
           (SELECT count(*) FROM tt WHERE counted)                                      AS teams,
           (SELECT count(DISTINCT s.state_code) FROM pyramid_competition_states s
              JOIN tr ON tr.id = s.competition_id)                                      AS states,
           (SELECT id FROM tr WHERE tr.slug = $1)                                       AS root_id)SQL";
} // namespace

PyramidController::PyramidController() {}

void PyramidController::registerRoutes(Router& router, const std::string& prefix) {
    router.get(prefix, [this](const Request& r) { return handleGet(r); });
    router.get(prefix + "/roots", [this](const Request& r) { return handleRoots(r); });
    router.get(prefix + "/territory", [this](const Request& r) { return handleTerritory(r); });
    router.get(prefix + "/proposal", [this](const Request& r) { return handleProposal(r); });
    router.get(prefix + "/state-borders", [this](const Request& r) { return handleStateBorders(r); });
    router.get(prefix + "/world", [this](const Request& r) { return handleWorld(r); });   // mig 5216
    router.get(prefix + "/county-lines", [this](const Request& r) { return handleCountyLines(r); });
    router.get(prefix + "/model-diff", [this](const Request& r) { return handleModelDiff(r); });
    router.get(prefix + "/club", [this](const Request& r) { return handleClub(r); });
    router.get(prefix + "/forecast", [this](const Request& r) { return handleForecast(r); });   // mig 1448
    router.post(prefix + "/club", [this](const Request& r) { return handleClubSave(r); });
    router.post(prefix + "/zone-rules", [this](const Request& r) { return handleZoneRules(r); });
}

// GET /api/pyramid/proposal (mig 1241) — the map's proposal layer: every
// region (live conference with its proposed border, or a proposed new one)
// with its people and a label point (population-weighted centre of its
// counties), the watch list (developing proposals, no region), the bar
// (smallest live conference's metro area, mig 1265) and the border lines.  All computed
// by fh_pyramid_proposal_refresh(); this only reads.
// ?model=<code> (mig 1298, owner: "pills to select diff models. city(s)
// center, metro(s) center, pop center of mass"): which centre model's map —
// each one's finished map is a snapshot in pyramid_model_*; unknown or not
// computed yet → the official one.  + models (the pills) and ghosts (the
// other models' traffic borders, drawn faint — owner: "ghost lines on").
Response PyramidController::handleProposal(const Request& request) {
    try {
        auto* db = Database::getInstance();
        json regions = json::array(), watch = json::array(), borders = json::array();
        json models = json::array(), ghosts = json::array();
        std::string model, official;
        const std::string want = request.getQueryParam("model");
        for (const auto& r : db->query("SELECT code, label, blurb, ghost_dash, is_official, computed_at IS NOT NULL AS ready"
                                        " FROM pyramid_centre_models ORDER BY sort_order")) {
            const std::string code = str(r, "code");
            const bool ready = r["ready"].as<bool>(), off = r["is_official"].as<bool>();
            if (off) official = code;
            if (ready && code == want) model = code;
            models.push_back({{"code", code}, {"label", str(r, "label")}, {"blurb", str(r, "blurb")},
                              {"ghost_dash", str(r, "ghost_dash")}, {"official", off}, {"ready", ready}});
        }
        if (model.empty()) model = official;
        const std::vector<std::string> mp{model};
        // Measure-by pills (mig 1308): code = the border kind each one draws.
        json measures = json::array();
        for (const auto& r : db->query("SELECT code, label, blurb, is_official FROM pyramid_measures ORDER BY sort_order"))
            measures.push_back({{"code", str(r, "code")}, {"label", str(r, "label")}, {"blurb", str(r, "blurb")},
                                {"official", r["is_official"].as<bool>()}});
        for (const auto& r : db->query(R"SQL(
                SELECT COALESCE('c' || pc.conference_id, 'p' || pc.proposed_id) AS key,
                       pc.conference_id, pc.proposed_id, pc.plan, p.from_conference_id,   -- mig 1274
                       COALESCE(c.short_name, c.name, p.name) AS name, p.note, p.tier,
                       COALESCE(p.core_population, cm.population) AS core_population,  -- live: its metro (mig 1269)
                       COALESCE(c.color, p.color) AS color,
                       COALESCE(st.tract_population, sum(k.population)) AS population, count(*) AS counties,   -- tracts (mig 1283)
                       sum(k.lat * k.population) / NULLIF(sum(k.population), 0) AS lat,
                       sum(k.lon * k.population) / NULLIF(sum(k.population), 0) AS lon,
                       COALESCE((SELECT string_agg(a.label, ' · ' ORDER BY a.label) FROM pyramid_proposed_anchors a WHERE a.proposed_id = pc.proposed_id), cm.city) AS anchors,
                       COALESCE(c.id, 0) AS sort1, COALESCE(p.sort_order, 0) AS sort2,
                       st.span_km, st.area_km2, dt.km AS drive_km, dt.minutes AS drive_min,      -- the pill (mig 1270)
                       ka.name || ', ' || ka.state AS far_a, kb.name || ', ' || kb.state AS far_b,
                       rc.lat AS center_lat, rc.lon AS center_lon,  -- the point it is measured from (mig 1283)
                       (SELECT json_agg(json_build_object('lat', rp.lat, 'lon', rp.lon, 'label', rp.label, 'weight', rp.weight, 'base', rp.is_base)
                                        ORDER BY rp.weight DESC)::text
                          FROM pyramid_model_region_points rp
                         WHERE rp.model = $1 AND rp.plan = pc.plan AND rp.conference_id IS NOT DISTINCT FROM pc.conference_id
                           AND rp.proposed_id IS NOT DISTINCT FROM pc.proposed_id) AS points   -- every measuring point (mig 1285)
                  FROM pyramid_model_counties pc
                  JOIN pyramid_counties k ON k.fips = pc.fips
                  LEFT JOIN pyramid_competitions c ON c.id = pc.conference_id
                  LEFT JOIN pyramid_proposed_conferences p ON p.id = pc.proposed_id
                  LEFT JOIN pyramid_conference_metro cm ON cm.conference_id = pc.conference_id
                  LEFT JOIN pyramid_model_region_stats st ON st.model = $1 AND st.region = COALESCE('c' || pc.conference_id, 'p' || pc.proposed_id)
                  LEFT JOIN pyramid_drive_times dt ON dt.a_fips = st.a_fips AND dt.b_fips = st.b_fips
                  LEFT JOIN pyramid_counties ka ON ka.fips = st.a_fips
                  LEFT JOIN pyramid_counties kb ON kb.fips = st.b_fips
                  LEFT JOIN pyramid_model_region_centers rc ON rc.model = $1 AND rc.plan = pc.plan
                        AND rc.conference_id IS NOT DISTINCT FROM pc.conference_id AND rc.proposed_id IS NOT DISTINCT FROM pc.proposed_id
                 WHERE pc.model = $1
                 GROUP BY pc.plan, p.from_conference_id, pc.conference_id, pc.proposed_id, c.id, c.short_name, c.name, c.color, p.name, p.note, p.tier, p.core_population, p.sort_order, p.color, cm.population, cm.city,
                          st.span_km, st.area_km2, st.tract_population, dt.km, dt.minutes, ka.name, ka.state, kb.name, kb.state, rc.lat, rc.lon
                 ORDER BY pc.proposed_id IS NOT NULL, sort1, sort2)SQL", mp)) {
            regions.push_back({{"key", str(r, "key")}, {"conference_id", intOrNull(r, "conference_id")},
                               {"proposed_id", intOrNull(r, "proposed_id")}, {"name", str(r, "name")},
                               {"plan", str(r, "plan")}, {"from_conference_id", intOrNull(r, "from_conference_id")},
                               {"note", strOrNull(r, "note")}, {"tier", strOrNull(r, "tier")},
                               {"core_population", r["core_population"].is_null() ? json(nullptr) : json(r["core_population"].as<long long>())},
                               {"population", r["population"].as<long long>()}, {"counties", num(r, "counties")},
                               {"lat", r["lat"].as<double>()}, {"lon", r["lon"].as<double>()},
                               {"anchors", strOrNull(r, "anchors")}, {"color", strOrNull(r, "color")},
                               {"span_km", r["span_km"].is_null() ? json(nullptr) : json(r["span_km"].as<double>())},
                               {"area_km2", r["area_km2"].is_null() ? json(nullptr) : json(r["area_km2"].as<double>())},
                               {"drive_km", r["drive_km"].is_null() ? json(nullptr) : json(r["drive_km"].as<double>())},
                               {"drive_min", r["drive_min"].is_null() ? json(nullptr) : json(r["drive_min"].as<double>())},
                               {"far_a", strOrNull(r, "far_a")}, {"far_b", strOrNull(r, "far_b")},
                               {"center_lat", r["center_lat"].is_null() ? json(nullptr) : json(r["center_lat"].as<double>())},
                               {"center_lon", r["center_lon"].is_null() ? json(nullptr) : json(r["center_lon"].as<double>())},
                               {"points", r["points"].is_null() ? json::array() : json::parse(str(r, "points"), nullptr, false)}});
        }
        for (const auto& r : db->query(R"SQL(
                SELECT p.name, p.note, p.tier, p.core_population,
                       avg(k.lat) AS lat, avg(k.lon) AS lon, string_agg(a.label, ' · ' ORDER BY a.label) AS anchors
                  FROM pyramid_proposed_conferences p
                  JOIN pyramid_proposed_anchors a ON a.proposed_id = p.id
                  JOIN pyramid_counties k ON k.fips = a.fips
                 WHERE p.developing   -- a proposal with a region is in regions (mig 1270: all are)
                   AND NOT EXISTS (SELECT 1 FROM pyramid_model_counties pc WHERE pc.model = $1 AND pc.proposed_id = p.id)
                 GROUP BY p.id ORDER BY p.sort_order)SQL", mp)) {
            watch.push_back({{"name", str(r, "name")}, {"note", strOrNull(r, "note")}, {"tier", strOrNull(r, "tier")},
                             {"core_population", r["core_population"].is_null() ? json(nullptr) : json(r["core_population"].as<long long>())},
                             {"lat", r["lat"].as<double>()}, {"lon", r["lon"].as<double>()}, {"anchors", strOrNull(r, "anchors")}});
        }
        // a_left (mig 1249): region a lies on the left of the line's direction.
        // + the borders carried out to sea (mig 1252, scripts/pyramid-sea-borders.py;
        //   both kinds since mig 1287)
        // kind = the Measure-by pill (mig 1308): 'travel' drive × traffic,
        // 'plain' drive alone, 'straight' km — each a whole border; the page
        // draws the picked one.
        for (const auto& r : db->query("SELECT region_a, region_b, line::text AS line, a_left, kind FROM pyramid_model_borders WHERE model = $1", mp))
            borders.push_back({{"a", str(r, "region_a")}, {"b", str(r, "region_b")}, {"line", json::parse(str(r, "line"), nullptr, false)},
                               {"a_left", r["a_left"].as<bool>()}, {"kind", str(r, "kind")}});
        // Ghosts (mig 1298): every other computed model's borders, land + sea,
        // every measure (mig 1308: the page shows the picked measure's).
        for (const auto& r : db->query("SELECT model, region_a, kind, line::text AS line FROM pyramid_model_borders"
                                        " WHERE model <> $1", mp))
            ghosts.push_back({{"model", str(r, "model")}, {"a", str(r, "region_a")}, {"kind", str(r, "kind")},
                              {"line", json::parse(str(r, "line"), nullptr, false)}});
        // The neutral zone (mig 1255): counties the measures disagree on —
        // each county's owner per measure (mig 1308 adds straight); the page
        // tints the ones where the picked measure parts from the official.
        json neutral = json::array();
        for (const auto& r : db->query(R"SQL(
                SELECT k.fips, k.name, k.state, k.geometry::text AS g, pc.plan,
                       COALESCE('c' || pc.conference_id, 'p' || pc.proposed_id) AS travel,
                       COALESCE('c' || pc.plain_conference_id, 'p' || pc.plain_proposed_id) AS plain,
                       COALESCE('c' || pc.straight_conference_id, 'p' || pc.straight_proposed_id) AS straight
                  FROM pyramid_model_counties pc JOIN pyramid_counties k ON k.fips = pc.fips
                 WHERE pc.model = $1
                   AND (pc.conference_id IS DISTINCT FROM pc.plain_conference_id
                        OR pc.proposed_id IS DISTINCT FROM pc.plain_proposed_id
                        OR pc.conference_id IS DISTINCT FROM pc.straight_conference_id
                        OR pc.proposed_id IS DISTINCT FROM pc.straight_proposed_id))SQL", mp))
            neutral.push_back({{"type", "Feature"},
                               {"properties", {{"fips", str(r, "fips")}, {"name", str(r, "name")}, {"state", str(r, "state")}, {"plan", str(r, "plan")},
                                               {"travel", str(r, "travel")}, {"plain", str(r, "plain")},
                                               {"straight", str(r, "straight")}}},
                               {"geometry", json::parse(str(r, "g"), nullptr, false)}});
        // The bar (mig 1265): the smallest metro area anchoring a live conference.
        auto bar = db->query("SELECT bar FROM pyramid_proposal_bar");
        // The rules that make conferences, highest first (mig 1279) — public, shown in ☰.
        json rules = json::array();
        for (const auto& r : db->query("SELECT rank, title, body FROM pyramid_conference_rules ORDER BY rank"))
            rules.push_back({{"rank", num(r, "rank")}, {"title", str(r, "title")}, {"body", str(r, "body")}});
        return jsonOut(HttpStatus::OK, {{"model", model}, {"models", models}, {"measures", measures}, {"ghosts", ghosts},
                                        {"regions", regions}, {"watch", watch}, {"borders", borders},
                                        {"neutral", {{"type", "FeatureCollection"}, {"features", neutral}}},
                                        {"rules", rules},
                                        {"bar", bar.empty() || bar[0]["bar"].is_null() ? json(nullptr) : json(bar[0]["bar"].as<long long>())}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] proposal: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /api/pyramid/model-diff (mig 1304) — where the centre models
// disagree, for the map's ☰: per plan the counties (and people) whose
// conference changes between computed models (pyramid_model_county_diff),
// and every feeder club whose conference depends on the model
// (pyramid_model_team_scores): per model its conference and the margin
// (minutes × traffic factor) over the runner-up.  One row a club — teams of
// one club at one ground score the same.
Response PyramidController::handleModelDiff(const Request&) {
    try {
        auto* db = Database::getInstance();
        json counties = json::object();
        for (const auto& r : db->query("SELECT plan, count(*) AS n, COALESCE(sum(population), 0) AS people FROM pyramid_model_county_diff GROUP BY plan"))
            counties[str(r, "plan")] = {{"counties", r["n"].as<long long>()}, {"people", r["people"].as<long long>()}};
        auto tot = db->query("SELECT count(DISTINCT club_id) AS n FROM pyramid_model_team_scores WHERE rank = 1");
        json clubs = json::array();
        std::map<int, size_t> at;
        for (const auto& r : db->query(R"SQL(
                WITH s AS (SELECT * FROM pyramid_model_team_scores WHERE rank <= 2),
                     moved AS (SELECT team_id FROM s WHERE rank = 1 GROUP BY team_id HAVING count(DISTINCT conference_id) > 1),
                     one AS (SELECT DISTINCT ON (s.club_id) s.team_id FROM s JOIN moved USING (team_id) ORDER BY s.club_id, s.team_id)
                SELECT a.club_id, COALESCE(pc.name, a.team) AS name, a.lat, a.lon, a.model, a.conference_id,
                       b.score - a.score AS margin
                  FROM s a
                  JOIN one ON one.team_id = a.team_id
                  LEFT JOIN s b ON b.team_id = a.team_id AND b.model = a.model AND b.rank = 2
                  LEFT JOIN pyramid_clubs pc ON pc.id = a.club_id
                 WHERE a.rank = 1
                 ORDER BY COALESCE(pc.name, a.team), a.model)SQL")) {
            const int cid = num(r, "club_id");
            auto it = at.find(cid);
            if (it == at.end()) {
                it = at.emplace(cid, clubs.size()).first;
                clubs.push_back({{"club_id", cid}, {"name", str(r, "name")}, {"lat", r["lat"].as<double>()},
                                 {"lon", r["lon"].as<double>()}, {"by_model", json::object()}});
            }
            clubs[it->second]["by_model"][str(r, "model")] = {
                {"conference_id", num(r, "conference_id")},
                {"margin", r["margin"].is_null() ? json(nullptr) : json(r["margin"].as<double>())}};
        }
        return jsonOut(HttpStatus::OK, {{"counties", counties}, {"clubs", clubs},
                                        {"total_clubs", tot.empty() ? 0 : tot[0]["n"].as<long long>()}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] model-diff: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /api/pyramid/county-lines (mig 1276) — shared county edges for the
// "County lines" switch: [[[lat, lon], …], …], computed once into pyramid_county_lines.
Response PyramidController::handleCountyLines(const Request&) {
    try {
        auto rows = Database::getInstance()->query("SELECT COALESCE(json_agg(line ORDER BY id), '[]')::text AS lines FROM pyramid_county_lines");
        return jsonOut(HttpStatus::OK, {{"lines", json::parse(rows.empty() ? std::string("[]") : str(rows[0], "lines"), nullptr, false)}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] county-lines: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /api/pyramid/state-borders (mig 1257) — state lines for the map:
// [[[lat, lon], …], …], computed once into pyramid_state_borders.
// GET /api/pyramid/world (mig 5216, owner 12/01: "pick country then it would show thier pyradmid"): every country
// with its pyramids (the country picker). ?p=<pyramid slug> also returns that pyramid's leagues, men and women, each
// with its tier and its level in the country's whole pyramid (tier + top_level − 1: NCAA Division I = level 4).
// Filled by scripts/pyramid-world/{load,ncaa,deepen}.py; this only reads. A league's src = the "<X> football league
// system" article its level came from (mig 5260; null = the pyramid's own source_url). clubs = every club the
// country's club list names (mig 5270, England first), league = its league row's id where one matched.
Response PyramidController::handleWorld(const Request& request) {
    try {
        auto* db = Database::getInstance();
        auto countries = db->query(
            "SELECT COALESCE(json_agg(json_build_object('slug', c.slug, 'name', c.name, 'confed', c.confed, 'pyramids', "
            "  (SELECT COALESCE(json_agg(json_build_object('slug', p.slug, 'name', p.name, 'top_level', p.top_level, "
            "     'affiliated', p.affiliated) ORDER BY p.sort_order, p.name), '[]') FROM world_pyramids p WHERE p.country_id = c.id)) "
            "  ORDER BY c.name), '[]')::text AS j FROM world_countries c");
        json out = {{"countries", json::parse(countries.empty() ? std::string("[]") : str(countries[0], "j"), nullptr, false)}};
        const std::string want = request.getQueryParam("p");
        if (!want.empty()) {
            auto rows = db->query(
                "SELECT json_build_object('slug', p.slug, 'name', p.name, 'country', c.name, 'country_slug', c.slug, "
                "  'top_level', p.top_level, 'affiliated', p.affiliated, 'source_url', p.source_url, 'fetched_at', p.fetched_at, "
                "  'leagues', (SELECT COALESCE(json_agg(json_build_object('id', l.id, 'gender', l.gender, 'tier', l.tier, "
                "     'level', l.tier + p.top_level - 1, 'name', l.name, 'group', l.group_name, 'wiki', l.wiki_title, "
                "     'teams', l.team_count, 'src', l.source_url) ORDER BY l.gender, l.tier, l.group_name NULLS FIRST, l.sort_order), '[]') "
                "     FROM world_pyramid_leagues l WHERE l.pyramid_id = p.id), "
                "  'clubs', (SELECT COALESCE(json_agg(json_build_object('gender', k.gender, 'name', k.name, 'nick', k.nickname, "
                "     'wiki', k.wiki_title, 'level', k.level + p.top_level - 1, 'league', k.league_id, 'league_text', k.league_text, "
                "     'src', k.source_url) ORDER BY k.level, k.name), '[]') FROM world_pyramid_clubs k WHERE k.pyramid_id = p.id))::text AS j "
                "FROM world_pyramids p JOIN world_countries c ON c.id = p.country_id WHERE p.slug = $1", {want});
            if (rows.empty()) return jsonError(HttpStatus::NOT_FOUND, "no such pyramid");
            out["pyramid"] = json::parse(str(rows[0], "j"), nullptr, false);
        }
        return jsonOut(HttpStatus::OK, out);
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] world: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response PyramidController::handleStateBorders(const Request&) {
    try {
        auto rows = Database::getInstance()->query("SELECT COALESCE(json_agg(line ORDER BY id), '[]')::text AS lines FROM pyramid_state_borders");
        return jsonOut(HttpStatus::OK, {{"lines", json::parse(rows.empty() ? std::string("[]") : str(rows[0], "lines"), nullptr, false)}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] state-borders: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /api/pyramid/territory?conf=<id> (mig 852) — a conference's ground:
// its counties (pyramid_county_conference: the official centre model's
// drive-time map, mig 1303, or a county override) as GeoJSON, the population inside, and its Sunday
// drive times (PyramidSync::conferenceTravel).
Response PyramidController::handleTerritory(const Request& request) {
    const std::string conf = request.getQueryParam("conf");
    if (conf.empty() || conf.find_first_not_of("0123456789") != std::string::npos) return jsonError(HttpStatus::BAD_REQUEST, "conf required");
    try {
        auto rows = Database::getInstance()->query(
            "SELECT k.fips, k.name, k.state, k.population, k.geometry::text AS geometry "
            "  FROM pyramid_county_conference cc JOIN pyramid_counties k ON k.fips = cc.fips "
            " WHERE cc.conference_id = $1::int ORDER BY k.fips", {conf});
        json features = json::array();
        long long population = 0;
        for (const auto& r : rows) {
            population += r["population"].as<long long>();
            features.push_back({{"type", "Feature"},
                                {"properties", {{"fips", str(r, "fips")}, {"name", str(r, "name")}, {"state", str(r, "state")},
                                                {"population", r["population"].as<long long>()}}},
                                {"geometry", json::parse(str(r, "geometry"), nullptr, false)}});
        }
        // The main city (mig 860): its outline, its collar counties, and the
        // conference's APSL teams in three rings — inside the city limits;
        // in a core or bordering (collar) county; further out.
        json city = PyramidSync::cityOutline(std::stoi(conf));
        if (city.is_object()) {
            auto* db = Database::getInstance();
            auto ring = db->query(R"SQL(
                WITH m AS (SELECT core_fips FROM pyramid_main_cities WHERE competition_id = $1::int),
                     zone AS (SELECT unnest(core_fips) AS fips FROM m
                              UNION SELECT n.neighbour FROM pyramid_county_neighbours n, m WHERE n.fips = ANY (m.core_fips))
                SELECT k.fips, k.geometry::text AS g, k.fips = ANY ((SELECT core_fips FROM m)::text[]) AS core
                  FROM zone JOIN pyramid_counties k ON k.fips = zone.fips)SQL", {conf});
            std::vector<json> zoneGeoms;
            json collar = json::array();
            for (const auto& r : ring) {
                zoneGeoms.push_back(json::parse(str(r, "g"), nullptr, false));
                if (!r["core"].as<bool>()) collar.push_back(str(r, "fips"));
            }
            json inCity = json::array(), inCollar = json::array(), further = json::array();
            for (const auto& t : db->query(
                     "SELECT t.name, tc.lat, tc.lon FROM pyramid_team_conference tc JOIN pyramid_teams t ON t.id = tc.team_id "
                     " WHERE tc.conference_id = $1::int ORDER BY t.name", {conf})) {
                const double lat = t["lat"].as<double>(), lon = t["lon"].as<double>();
                if (!city["geometry"].is_null() && PyramidSync::inside(city["geometry"], lon, lat)) inCity.push_back(str(t, "name"));
                else if (std::any_of(zoneGeoms.begin(), zoneGeoms.end(), [&](const json& g) { return PyramidSync::inside(g, lon, lat); })) inCollar.push_back(str(t, "name"));
                else further.push_back(str(t, "name"));
            }
            city["collar_fips"] = collar;
            city["rings"] = {{"city", inCity}, {"collar", inCollar}, {"further", further}};
        }
        return jsonOut(HttpStatus::OK, {{"conference_id", std::stoi(conf)}, {"population", population},
                                        {"counties", features.size()},
                                        {"geojson", {{"type", "FeatureCollection"}, {"features", features}}},
                                        {"travel", PyramidSync::conferenceTravel(std::stoi(conf))},
                                        {"city", city}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] territory: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /api/pyramid/club?id=<pyramid club> (mig 856) — the club card: crest,
// year established, and per live team its table, place, record, effective
// zone, home ground, staff and roster (the roster read from the league's
// team page when a day old — PyramidSync::teamPeople).
Response PyramidController::handleClub(const Request& request) {
    const std::string id = request.getQueryParam("id");
    if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos) return jsonError(HttpStatus::BAD_REQUEST, "id required");
    try {
        auto* db = Database::getInstance();
        auto c = db->query("SELECT id, name, founded, logo_url FROM pyramid_clubs WHERE id = $1::int", {id});
        if (c.empty()) return jsonError(HttpStatus::NOT_FOUND, "No such club");
        auto teams = db->query(R"SQL(
            SELECT t.id, t.name, t.position, t.played, t.wins, t.draws, t.losses, t.points,
                   d.name AS division, coalesce(cm.short_name, cm.name) AS league, cm.kind,
                   v.name AS venue_name, v.address AS venue, s.team_page IS NOT NULL AS has_page,
                   to_char(t.people_fetched_at AT TIME ZONE 'America/New_York', 'Dy FMMM/FMDD FMHH12:MI AM') AS people_at,
                   (SELECT z.label FROM pyramid_zones_effective z
                     WHERE z.division_id = d.id AND t.position BETWEEN z.from_pos AND z.to_pos LIMIT 1) AS zone,
                   (SELECT k.color FROM pyramid_zones_effective z JOIN pyramid_zone_kinds k ON k.code = z.kind
                     WHERE z.division_id = d.id AND t.position BETWEEN z.from_pos AND z.to_pos LIMIT 1) AS zone_color
              FROM pyramid_teams t
              JOIN pyramid_divisions d ON d.id = t.division_id AND d.removed_at IS NULL
              JOIN pyramid_competitions cm ON cm.id = d.competition_id
              JOIN pyramid_sources s ON s.id = d.source_id
              LEFT JOIN pyramid_venues v ON v.id = t.venue_id
             WHERE t.pyramid_club_id = $1::int AND t.removed_at IS NULL
             ORDER BY (cm.kind = 'conference') DESC, cm.sort_order, d.name)SQL", {id});
        json out = json::array();
        for (const auto& t : teams) {
            const int tid = num(t, "id");
            if (t["has_page"].as<bool>()) PyramidSync::teamPeople(tid);
            json staff = json::array(), roster = json::array();
            for (const auto& p : db->query("SELECT kind, name, role, goals, assists, added_on FROM pyramid_team_people "
                                           " WHERE team_id = $1::int ORDER BY kind, sort", {std::to_string(tid)})) {
                if (str(p, "kind") == "staff") staff.push_back({{"name", str(p, "name")}, {"role", str(p, "role")}});
                else roster.push_back({{"name", str(p, "name")}, {"goals", intOrNull(p, "goals")}, {"assists", intOrNull(p, "assists")},
                                       {"added", strOrNull(p, "added_on")}});
            }
            auto at = db->query("SELECT to_char(people_fetched_at AT TIME ZONE 'America/New_York', 'Dy FMMM/FMDD FMHH12:MI AM') AS at "
                                "  FROM pyramid_teams WHERE id = $1::int", {std::to_string(tid)});
            out.push_back({{"id", tid}, {"name", str(t, "name")}, {"league", str(t, "league")}, {"division", str(t, "division")},
                           {"apsl", str(t, "kind") == "conference"}, {"pos", intOrNull(t, "position")},
                           {"gp", num(t, "played")}, {"w", num(t, "wins")}, {"d", num(t, "draws")}, {"l", num(t, "losses")},
                           {"pts", num(t, "points")}, {"zone", strOrNull(t, "zone")}, {"zone_color", strOrNull(t, "zone_color")},
                           {"venue_name", strOrNull(t, "venue_name")}, {"venue", strOrNull(t, "venue")},
                           {"roster_published", t["has_page"].as<bool>()},
                           {"people_at", at.empty() ? json(nullptr) : strOrNull(at[0], "at")},
                           {"staff", staff}, {"roster", roster}});
        }
        return jsonOut(HttpStatus::OK, {{"id", num(c[0], "id")}, {"name", str(c[0], "name")},
                                        {"founded", intOrNull(c[0], "founded")}, {"logo_url", strOrNull(c[0], "logo_url")},
                                        {"teams", out}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] club: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// POST /api/pyramid/club {club_id, founded} — the year established (club
// admins; null clears it).
Response PyramidController::handleClubSave(const Request& request) {
    if (!requireBearer(request)) return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
    if (!requireAdminLevel(request, {"club", "super"})) return jsonError(denialStatus(request), "Club admins only");
    try {
        json body = json::parse(request.getBody().empty() ? "{}" : request.getBody(), nullptr, false);
        if (body.is_discarded() || !body.is_object() || !body.contains("club_id") || !body["club_id"].is_number())
            return jsonError(HttpStatus::BAD_REQUEST, "club_id required");
        std::string founded;
        if (body.contains("founded") && body["founded"].is_number()) {
            const int y = body["founded"].get<int>();
            if (y < 1800 || y > 2100) return jsonError(HttpStatus::BAD_REQUEST, "a year between 1800 and 2100");
            founded = std::to_string(y);
        }
        Database::getInstance()->query("UPDATE pyramid_clubs SET founded = NULLIF($2, '')::smallint WHERE id = $1::int",
                                       {std::to_string(body["club_id"].get<int>()), founded});
        return jsonOut(HttpStatus::OK, {{"ok", true}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] club save: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /api/pyramid/roots — each pyramid's root league with its crest, for
// the picker tile (owner 2026-10-29: "use apsl logo at top of page and on
// button in main fh screen").  Reads only; never re-reads a source.
Response PyramidController::handleRoots(const Request& request) {
    if (!requireBearer(request)) return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
    try {
        json roots = json::array();
        for (const auto& r : Database::getInstance()->query(
                 "SELECT c.slug, c.name, c.short_name, o.logo_url FROM pyramid_competitions c "
                 "  LEFT JOIN leagues lg ON lg.id = c.league_id "
                 "  LEFT JOIN organizations o ON o.id = lg.organization_id "
                 " WHERE c.slug IS NOT NULL AND c.parent_id IS NULL AND c.is_active ORDER BY c.sort_order, c.id"))
            roots.push_back({{"slug", str(r, "slug")}, {"name", str(r, "name")},
                             {"short_name", strOrNull(r, "short_name")}, {"logo_url", strOrNull(r, "logo_url")}});
        return jsonOut(HttpStatus::OK, {{"roots", roots}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] roots: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// POST /api/pyramid/zone-rules  {division_id, direction: up|down|stay,
//   mode: default|none|custom, zones: [{kind, from, to}]}
// Owner 2026-10-29: "that should be default for all divisions conferences
// etc. but then those that differ we can edit over time."
Response PyramidController::handleZoneRules(const Request& request) {
    if (!requireBearer(request)) return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
    if (!requireAdminLevel(request, {"club", "super"})) return jsonError(denialStatus(request), "Club admins only");
    try {
        json body = json::parse(request.getBody().empty() ? "{}" : request.getBody(), nullptr, false);
        if (body.is_discarded() || !body.is_object()) return jsonError(HttpStatus::BAD_REQUEST, "Bad JSON");
        const int divisionId = body.value("division_id", 0);
        const std::string direction = body.value("direction", "");
        const std::string mode = body.value("mode", "");
        if (divisionId <= 0 || (direction != "up" && direction != "down" && direction != "stay")
            || (mode != "default" && mode != "none" && mode != "custom"))
            return jsonError(HttpStatus::BAD_REQUEST, "division_id, direction (up|down|stay) and mode (default|none|custom) required");

        auto* db = Database::getInstance();
        json rows = json::array();
        if (mode == "none") rows.push_back({{"kind", nullptr}, {"f", nullptr}, {"t", nullptr}});
        if (mode == "custom") {
            if (!body.contains("zones") || !body["zones"].is_array() || body["zones"].empty())
                return jsonError(HttpStatus::BAD_REQUEST, "custom needs at least one zone");
            for (const auto& z : body["zones"]) {
                const std::string kind = z.value("kind", "");
                const int from = z.value("from", 0), to = z.value("to", 0);
                if (from < 1 || to < from) return jsonError(HttpStatus::BAD_REQUEST, "places must run from >= 1 to >= from");
                // The kind must move the way this direction does ('stay' =
                // a kind that moves nowhere, e.g. playoff — mig 835).
                auto k = db->query("SELECT 1 FROM pyramid_zone_kinds WHERE code = $1 AND coalesce(moves, 'stay') = $2", {kind, direction});
                if (k.empty()) return jsonError(HttpStatus::BAD_REQUEST, "'" + kind + "' is not a " + direction + " zone");
                rows.push_back({{"kind", kind}, {"f", from}, {"t", to}});
            }
        }
        auto d = db->query("SELECT 1 FROM pyramid_divisions WHERE id = $1::int AND removed_at IS NULL", {std::to_string(divisionId)});
        if (d.empty()) return jsonError(HttpStatus::NOT_FOUND, "No such table");
        db->query(kReplaceOverridesSql, {std::to_string(divisionId), direction, rows.dump(),
                                         "set on #apsl by user " + std::to_string(bearerUserId(request))});
        return jsonOut(HttpStatus::OK, {{"ok", true}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] zone rules: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// 📈 Forecast (mig 1448), public like the page: one conference's season
// played out (models/PyramidForecast.h).  GET /api/pyramid/forecast?conference=<id>[&team=<id>&rating=<x>][&form_unit=games|weeks&form=<n>&form_fade=<pct>]
Response PyramidController::handleForecast(const Request& request) {
    try {
        const std::string c = request.getQueryParam("conference");
        if (c.empty() || c.find_first_not_of("0123456789") != std::string::npos) return jsonError(HttpStatus::BAD_REQUEST, "conference is required");
        // ?team=<pyramid_teams.id>&rating=<strength> — the what-if slider
        const std::string t = request.getQueryParam("team"), rt = request.getQueryParam("rating");
        int team = 0; double rating = 0;
        if (!t.empty() && t.find_first_not_of("0123456789") == std::string::npos && !rt.empty()) {
            try { team = std::stoi(t); rating = std::stod(rt); } catch (...) { team = 0; rating = 0; }
            if (!(rating > 0.05 && rating < 20)) { team = 0; rating = 0; }
        }
        // ?form_unit=games|weeks&form=<n> — the 📅 recent-form toggle + slider (mig 1772); 0 = the whole season
        std::string unit = request.getQueryParam("form_unit"); int form = 0, fade = -1;
        const std::string fd = request.getQueryParam("form_fade");   // % a game past the window counts of the one after it (mig 1773)
        if (!fd.empty() && fd.size() <= 3 && fd.find_first_not_of("0123456789") == std::string::npos) fade = std::stoi(fd);
        const std::string fm = request.getQueryParam("form");
        if (unit != "games" && unit != "weeks") unit.clear();
        else if (!fm.empty() && fm.size() <= 3 && fm.find_first_not_of("0123456789") == std::string::npos) form = std::stoi(fm);
        else unit.clear();
        return jsonOut(HttpStatus::OK, PyramidForecast::build(std::stoi(c), team, rating, unit, form, fade));
    } catch (const std::invalid_argument& e) {
        return jsonError(HttpStatus::NOT_FOUND, e.what());
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] forecast: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// Public (mig 870); ?refresh=1 re-reads every league site, so club admins only.
Response PyramidController::handleGet(const Request& request) {
    try {
        std::string root = request.getQueryParam("root");
        if (root.empty()) root = "apsl";
        PyramidSync::refreshIfStale(request.getQueryParam("refresh") == "1" && requireAdminLevel(request, {"club", "super"}));

        auto* db = Database::getInstance();
        const std::string cte = kTreeCte;
        auto tot = db->query(cte + kTotalsSql, {root});
        if (tot.empty() || tot[0]["root_id"].is_null()) return jsonError(HttpStatus::NOT_FOUND, "No such pyramid");

        json competitions = json::array();
        for (const auto& r : db->query(cte + kCompetitionsSql, {root})) {
            json states = json::array();
            const std::string st = str(r, "states");
            for (size_t p = 0; !st.empty();) {
                const size_t c = st.find(',', p);
                states.push_back(st.substr(p, c == std::string::npos ? std::string::npos : c - p));
                if (c == std::string::npos) break;
                p = c + 1;
            }
            json source = nullptr;
            if (!r["system"].is_null()) {
                source = {{"system", str(r, "system")},
                          {"ok", r["last_fetch_ok"].is_null() ? json(nullptr) : json(r["last_fetch_ok"].as<bool>())},
                          {"read_at", strOrNull(r, "read_at")}, {"ok_at", strOrNull(r, "ok_at")},
                          {"note", strOrNull(r, "last_fetch_note")}};
            }
            competitions.push_back({{"id", num(r, "id")}, {"parent_id", intOrNull(r, "parent_id")},
                                    {"kind", str(r, "kind")}, {"tier", num(r, "tier")}, {"name", str(r, "name")},
                                    {"short_name", strOrNull(r, "short_name")}, {"region", strOrNull(r, "region")},
                                    {"website_url", strOrNull(r, "website_url")}, {"standings_url", strOrNull(r, "standings_url")},
                                    {"logo_url", strOrNull(r, "logo_url")}, {"color", strOrNull(r, "color")},   // mig 1249
                                    {"lat", r["lat"].is_null() ? json(nullptr) : json(r["lat"].as<double>())},
                                    {"lon", r["lon"].is_null() ? json(nullptr) : json(r["lon"].as<double>())},
                                    {"states", states}, {"source", source}});
        }

        json divisions = json::array();
        std::map<int, size_t> at;    // division id → index in divisions
        for (const auto& r : db->query(cte + kTablesSql, {root})) {
            const int div = num(r, "division_id");
            if (!at.count(div)) {
                at[div] = divisions.size();
                divisions.push_back({{"id", div}, {"competition_id", num(r, "competition_id")}, {"name", str(r, "division")},
                                     {"counts", r["counted"].as<bool>()}, {"zones", json::array()},
                                     {"overrides", {{"up", nullptr}, {"stay", nullptr}, {"down", nullptr}}}, {"teams", json::array()}});
            }
            divisions[at[div]]["teams"].push_back({
                {"id", num(r, "team_id")}, {"pos", intOrNull(r, "position")}, {"name", str(r, "name")}, {"club", str(r, "club")},
                {"club_id", num(r, "club_id")},
                {"gp", num(r, "played")}, {"w", num(r, "wins")}, {"d", num(r, "draws")}, {"l", num(r, "losses")},
                {"gf", num(r, "goals_for")}, {"ga", num(r, "goals_against")}, {"gd", num(r, "goal_diff")},
                {"pts", num(r, "points")}});
        }
        for (const auto& r : db->query(cte + kZonesSql, {root})) {
            auto it = at.find(num(r, "division_id"));
            if (it == at.end()) continue;
            divisions[it->second]["zones"].push_back({{"kind", str(r, "kind")}, {"from", num(r, "from_pos")},
                                                      {"to", num(r, "to_pos")}, {"label", str(r, "label")},
                                                      {"color", str(r, "color")}, {"moves", strOrNull(r, "moves")}, {"origin", str(r, "origin")},
                                                      {"targets", strOrNull(r, "targets")}});
        }

        // overrides.{up,down}: null = defaults; [] = none; [{kind, from, to}] = custom.
        for (const auto& r : db->query(cte + kOverridesSql, {root})) {
            auto it = at.find(num(r, "division_id"));
            if (it == at.end()) continue;
            json& o = divisions[it->second]["overrides"][str(r, "direction")];
            if (o.is_null()) o = json::array();
            if (!r["kind"].is_null()) o.push_back({{"kind", str(r, "kind")}, {"from", num(r, "from_pos")}, {"to", num(r, "to_pos")},
                                                   {"until", strOrNull(r, "until")}});
        }

        json links = json::array();
        for (const auto& r : db->query(cte + kLinksSql, {root})) {
            // outlier_teams (mig 1238): the minority link of a table that
            // feeds two conferences — drawn from these teams' rows.
            json outliers = json::array();
            const std::string ot = r["outlier_teams"].is_null() ? std::string() : str(r, "outlier_teams");
            for (size_t p = 0; !ot.empty();) {
                const size_t c = ot.find(',', p);
                outliers.push_back(std::stoi(ot.substr(p, c == std::string::npos ? std::string::npos : c - p)));
                if (c == std::string::npos) break;
                p = c + 1;
            }
            links.push_back({{"lower", num(r, "lower_division")}, {"upper_division", intOrNull(r, "upper_division")},
                             {"upper_competition", intOrNull(r, "upper_competition_id")},
                             {"promotes", r["promotes"].as<bool>()}, {"relegates", r["relegates"].as<bool>()},
                             {"outlier_teams", outliers},
                             // mig 1260: a split table's links all carry their teams; majority = the column it sits under
                             {"majority", r["majority"].is_null() ? json(nullptr) : json(r["majority"].as<bool>())}});
        }

        json clubs = json::array();
        for (const auto& r : db->query(cte + kClubsSql, {root})) {
            json ids = json::array();
            const std::string list = str(r, "divisions");
            for (size_t p = 0; !list.empty();) {
                const size_t c = list.find(',', p);
                ids.push_back(std::stoi(list.substr(p, c == std::string::npos ? std::string::npos : c - p)));
                if (c == std::string::npos) break;
                p = c + 1;
            }
            clubs.push_back({{"id", num(r, "id")}, {"name", str(r, "name")}, {"divisions", ids}});
        }
        json places = json::array();
        for (const auto& r : db->query(cte + kPlacesSql, {root}))
            places.push_back({{"team_id", num(r, "team_id")}, {"club_id", num(r, "club_id")}, {"division_id", num(r, "division_id")},
                              {"name", str(r, "name")}, {"venue_name", strOrNull(r, "venue_name")}, {"venue", strOrNull(r, "address")},
                              {"lat", r["lat"].is_null() ? json(nullptr) : json(r["lat"].as<double>())},
                              {"lon", r["lon"].is_null() ? json(nullptr) : json(r["lon"].as<double>())}});

        json seasons = json::array();
        for (const auto& r : db->query(cte + kSeasonsSql, {root})) {
            json byComp = json::parse(r["by_comp"].is_null() ? "[]" : r["by_comp"].c_str(), nullptr, false);
            seasons.push_back({{"league_id", num(r, "league_id")}, {"name", str(r, "name")},
                               {"current", r["is_current"].as<bool>()}, {"games", num(r, "games")},
                               {"clubs", num(r, "clubs")}, {"teams", num(r, "teams")},
                               {"by_competition", byComp.is_discarded() ? json::array() : byComp}});
        }

        json kinds = json::array();
        for (const auto& r : db->query("SELECT code, label, moves, color FROM pyramid_zone_kinds ORDER BY sort_order, code"))
            kinds.push_back({{"code", str(r, "code")}, {"label", str(r, "label")}, {"moves", strOrNull(r, "moves")}, {"color", str(r, "color")}});

        json mapLayers = json::array();
        for (const auto& r : db->query("SELECT code, label, tile_url, overlay_url, attribution, max_zoom, darken, is_default "
                                       "  FROM pyramid_map_layers ORDER BY sort_order")) {
            mapLayers.push_back({{"code", str(r, "code")}, {"label", str(r, "label")}, {"tile_url", str(r, "tile_url")},
                                 {"overlay_url", strOrNull(r, "overlay_url")}, {"attribution", str(r, "attribution")},
                                 {"max_zoom", num(r, "max_zoom")}, {"darken", r["darken"].as<bool>()},
                                 {"is_default", r["is_default"].as<bool>()}});
        }

        // Detail layers switched in ☰ (mig 1276): place names, roads, rivers, county lines.
        json mapOverlays = json::array();
        for (const auto& r : db->query("SELECT code, kind, tile_url, attribution, max_zoom, def_on FROM pyramid_map_overlays ORDER BY sort_order"))
            mapOverlays.push_back({{"code", str(r, "code")}, {"kind", str(r, "kind")}, {"tile_url", strOrNull(r, "tile_url")},
                                   {"attribution", strOrNull(r, "attribution")}, {"max_zoom", num(r, "max_zoom")},
                                   {"def_on", r["def_on"].as<bool>()}});

        // Above the pyramid (mig 1833): the professional divisions, each
        // league with its tables — tiers top first.
        json pro = json::array();
        {
            auto pr = db->query(
                "SELECT COALESCE(json_agg(json_build_object('tier', t.tier, 'label', t.label, 'standards', t.by_standards, 'beside', t.beside_pyramid, 'leagues', "
                "         (SELECT COALESCE(json_agg(json_build_object('id', l.id, 'name', l.name, 'read_at', to_char(l.last_ok_at, 'YYYY-MM-DD'), 'field', COALESCE(l.feed_system = 'espn_teams', false), 'names_only', COALESCE(l.feed_system = 'wikipedia_club_list', false), 'url', l.website_url, "
                "                   'calendar', l.calendar, 'side', l.pyramid_side, 'feeds', l.feeds_league_id, 'feeds_tables', l.feeds_tables, 'feed_kind', l.feed_kind, "
                "                   'feed_kind_label', (SELECT k.label FROM pro_league_feed_kinds k WHERE k.code = l.feed_kind), 'tables', "
                "                   (SELECT COALESCE(json_agg(json_build_object('id', tb.id, 'name', tb.name, 'teams', "
                "                             (SELECT COALESCE(json_agg(json_build_object('name', tm.name, 'pos', tm.position, 'gp', tm.played, 'w', tm.wins, 'd', tm.draws, "
                "                                       'l', tm.losses, 'gf', tm.goals_for, 'ga', tm.goals_against, 'gd', tm.goals_for - tm.goals_against, 'pts', tm.points) "
                "                                     ORDER BY tm.position NULLS LAST, tm.points DESC, tm.name), '[]'::json) "
                "                                FROM pro_league_teams tm WHERE tm.table_id = tb.id)) ORDER BY tb.sort_order), '[]'::json) "
                "                      FROM pro_league_tables tb WHERE tb.league_id = l.id)) ORDER BY l.sort_order), '[]'::json) "
                "            FROM pro_leagues l WHERE l.tier = t.tier AND l.is_active)) ORDER BY t.tier), '[]'::json)::text AS j "
                "  FROM pro_league_tiers t");
            if (!pr.empty() && !pr[0]["j"].is_null()) { json j = json::parse(pr[0]["j"].c_str(), nullptr, false); if (j.is_array()) pro = j; }
        }

        // Season calendars (mig 1845): the pills, and the pyramid's own (its root's).
        json calendars = json::array();
        for (const auto& c : db->query("SELECT code, label FROM season_calendars ORDER BY sort_order, code"))
            calendars.push_back({{"code", c["code"].c_str()}, {"label", c["label"].c_str()}});
        json rootCalendar = nullptr, rootSide = nullptr;   // the root's side of the 3D pyramid (mig 1871)
        {
            auto rc = db->query("SELECT calendar, pyramid_side FROM pyramid_competitions WHERE id = $1::int", {std::to_string(num(tot[0], "root_id"))});
            if (!rc.empty() && !rc[0]["calendar"].is_null()) rootCalendar = rc[0]["calendar"].c_str();
            if (!rc.empty() && !rc[0]["pyramid_side"].is_null()) rootSide = rc[0]["pyramid_side"].as<int>();
        }

        return jsonOut(HttpStatus::OK, {
            {"pro", pro}, {"calendars", calendars}, {"calendar", rootCalendar}, {"side", rootSide},
            {"root_id", num(tot[0], "root_id")},
            {"totals", {{"leagues", num(tot[0], "leagues")}, {"clubs", num(tot[0], "clubs")},
                        {"teams", num(tot[0], "teams")}, {"states", num(tot[0], "states")}}},
            {"competitions", competitions}, {"divisions", divisions}, {"links", links}, {"zone_kinds", kinds},
            {"clubs", clubs}, {"places", places}, {"seasons", seasons}, {"map_layers", mapLayers}, {"map_overlays", mapOverlays}});
    } catch (const std::exception& e) {
        std::cerr << "[pyramid] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}
