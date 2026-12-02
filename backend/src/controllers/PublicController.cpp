#include "PublicController.h"
#include "../core/Crypto.h"
#include "../models/RsvpBoard.h"
#include "../services/MagicLinkService.h"
#include "../services/TwilioService.h"
#include "../models/MessageCopy.h"
#include <map>
#include <cstdlib>
#include <set>
#include "../models/WelcomeLog.h"
#include <sstream>
#include <regex>
#include <iostream>
#include "../third_party/json.hpp"

PublicController::PublicController() {
    db_ = Database::getInstance();
}

void PublicController::registerRoutes(Router& router, const std::string& prefix) {
    // prefix == "/api/public"
    router.get(prefix + "/teams",                [this](const Request& r) { return handleListTeams(r); });
    router.get(prefix + "/teams/:slug",          [this](const Request& r) { return handleGetTeam(r); });
    router.get(prefix + "/teams/:slug/gameday",  [this](const Request& r) { return handleGetGameday(r); });
    router.get(prefix + "/teams/:slug/lineup",   [this](const Request& r) { return handleGetLineup(r); });
    router.get(prefix + "/teams/:slug/schedule", [this](const Request& r) { return handleGetSchedule(r); });
    router.get(prefix + "/leagueapps-registration-links", [this](const Request& r) { return handleGetRegistrationLinks(r); });
    router.get(prefix + "/program-copy",         [this](const Request& r) { return handleGetProgramCopy(r); });
    router.get(prefix + "/holiday-theme",        [this](const Request& r) { return handleGetHolidayTheme(r); });   // mig 1951
    router.get(prefix + "/profiles",             [this](const Request& r) { return handleListProfiles(r); });      // mig 5233
    router.get(prefix + "/profiles/:slug",       [this](const Request& r) { return handleGetProfile(r); });        // mig 5233
    router.get(prefix + "/profiles/:slug/mentions", [this](const Request& r) { return handleGetProfileMentions(r); }); // mig 5234
    router.post(prefix + "/sms-opt-in",          [this](const Request& r) { return handlePostSmsOptIn(r); });
    router.get(prefix + "/sms-opt-in/prefill",   [this](const Request& r) { return handleGetSmsOptInPrefill(r); });
    router.get(prefix + "/roll-call",            [this](const Request& r) { return handleGetRollCall(r); });
    router.post(prefix + "/twilio/sms-inbound",  [this](const Request& r) { return handleTwilioSmsInbound(r); });
    router.post(prefix + "/twilio/sms-status",   [this](const Request& r) { return handleTwilioSmsStatus(r); });
}

// ─── GET /api/public/teams ───────────────────────────────────────────────────
// Directory of teams for a public "find your team's schedule" index page.
// Filtered the same way the rosters boards / /api/coach/teams decide a team
// "operates" (board_sort_order IS NOT NULL AND is_active = true) so internal
// buckets/pools/archived-legacy teams don't show up in a public list.
Response PublicController::handleListTeams(const Request& request) {
    // One row per (section, team).  A team is listed when it has at least
    // one league schedule link (team_schedule_links, mig 361).  A section with
    // club_sections.schedule_section_id set lists that section's teams
    // instead of its own — Girls play on the Boys teams.
    try {
        pqxx::result result = db_->query(
            "SELECT cs.name AS section_name, "
            "       t.slug, t.name, t.label, t.gender_category, "
            "       COALESCE(t.logo_url,'') AS logo_url, "
            "       d.name AS division_name, "
            "       COALESCE((SELECT json_agg(json_build_object('label', l.label, 'url', l.url) "
            "                                 ORDER BY l.sort_order, l.id) "
            "                   FROM team_schedule_links l WHERE l.team_id = t.id), "
            "                '[]'::json)::text AS links "
            "FROM club_sections cs "
            "JOIN teams t ON t.club_section_id = COALESCE(cs.schedule_section_id, cs.id) "
            "LEFT JOIN divisions d ON d.id = t.division_id "
            "WHERE t.is_active = true "
            "  AND t.board_sort_order IS NOT NULL "
            "  AND EXISTS (SELECT 1 FROM team_schedule_links l WHERE l.team_id = t.id) "
            "ORDER BY cs.sort_order, t.board_sort_order");

        auto strOrNull = [](const pqxx::row& row, const char* col) {
            return row[col].is_null() ? std::string("null")
                : "\"" + escapeJson(row[col].as<std::string>()) + "\"";
        };

        std::ostringstream data;
        data << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) data << ",";
            first = false;
            data << "{"
                 << "\"section\":\"" << escapeJson(row["section_name"].as<std::string>()) << "\","
                 << "\"slug\":" << strOrNull(row, "slug") << ","
                 << "\"name\":\"" << escapeJson(row["name"].as<std::string>()) << "\","
                 << "\"label\":" << strOrNull(row, "label") << ","
                 << "\"logo_url\":\"" << escapeJson(row["logo_url"].as<std::string>()) << "\","
                 << "\"gender_category\":" << strOrNull(row, "gender_category") << ","
                 << "\"division_name\":" << strOrNull(row, "division_name") << ","
                 << "\"links\":" << row["links"].as<std::string>()
                 << "}";
        }
        data << "]";

        return Response(HttpStatus::OK,
                        createJSONResponse(true, "Teams retrieved", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleListTeams: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Database error"));
    }
}

// ─── LeagueApps registration links ──────────────────────────────────────────
// Unauthenticated: these are public signup links by design (they're meant to
// be handed to leads/members), so no auth gate is needed here. Only rows
// with a non-null registration_url are returned — inactive-variant programs
// intentionally have none (no "register again" CTA for members already
// demoted to inactive).
//
// Members only (owner 2026-08-26: "only link to share to public is the real
// member links", "we don't share pickup link yet"). The pickup rows stay in
// leagueapps_programs — they are the truth for that programme and the
// pickup flow will want them — but this endpoint is the public one, so what
// it hands out is what can end up in a recruiting email, a flyer, or an ad.
// Serving pickup alongside membership is how a lead registers for the free
// drop-in tier believing they joined the club (person 22546, 2026-08-07),
// and program-info.js was the only thing standing between the two: it
// filters to variant='active' client-side, so a future caller that skipped
// that filter would have been handed a pickup link with no warning. Filter
// at the source instead; the client-side filter stays as belt and braces.
//
// Reversible in one line when pickup goes public.
Response PublicController::handleGetRegistrationLinks(const Request& request) {
    try {
        pqxx::result result = db_->query(
            "SELECT category, variant, registration_url "
            "FROM leagueapps_programs "
            "WHERE registration_url IS NOT NULL "
            "  AND variant = 'active' "
            "ORDER BY category, variant");

        std::ostringstream data;
        data << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) data << ",";
            first = false;
            data << "{"
                 << "\"category\":\"" << escapeJson(row["category"].as<std::string>()) << "\","
                 << "\"variant\":\"" << escapeJson(row["variant"].as<std::string>()) << "\","
                 << "\"registrationUrl\":\"" << escapeJson(row["registration_url"].as<std::string>()) << "\""
                 << "}";
        }
        data << "]";

        return Response(HttpStatus::OK,
                        createJSONResponse(true, "Registration links retrieved", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetRegistrationLinks: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Database error"));
    }
}

// ─── Live match resolution ──────────────────────────────────────────────────
// Single SQL using COALESCE of subqueries:
//   1) manually pinned match (when live_match_pinned=true)
//   2) earliest scheduled/in_progress/postponed match (status NOT IN completed/cancelled)
//   3) fallback: most recent completed match
int PublicController::resolveLiveMatchId(int team_id) {
    try {
        std::string sql =
            "SELECT COALESCE("
            "  CASE WHEN t.live_match_pinned THEN t.live_match_id END,"
            "  (SELECT m.id FROM matches m"
            "    WHERE (m.home_team_id = t.id OR m.away_team_id = t.id)"
            "      AND m.match_status_id NOT IN (3, 4)"
            "    ORDER BY m.match_date ASC, m.match_time ASC NULLS FIRST"
            "    LIMIT 1),"
            "  (SELECT m.id FROM matches m"
            "    WHERE (m.home_team_id = t.id OR m.away_team_id = t.id)"
            "      AND m.match_status_id = 3"
            "    ORDER BY m.match_date DESC, m.match_time DESC NULLS LAST"
            "    LIMIT 1)"
            ") AS live_match_id "
            "FROM teams t WHERE t.id = $1::int";
        pqxx::result r = db_->query(sql, {std::to_string(team_id)});
        if (r.empty() || r[0]["live_match_id"].is_null()) return 0;
        return r[0]["live_match_id"].as<int>();
    } catch (const std::exception& e) {
        std::cerr << "❌ resolveLiveMatchId(" << team_id << "): " << e.what() << std::endl;
        return 0;
    }
}

// ─── Team lookup by slug ────────────────────────────────────────────────────
bool PublicController::loadTeamBySlug(const std::string& slug,
                                     int& team_id, std::string& team_name,
                                     std::string& logo_url,
                                     bool& live_pinned, int& pinned_match_id) {
    team_id = 0;
    pinned_match_id = 0;
    live_pinned = false;
    try {
        std::string sql =
            "SELECT id, name, COALESCE(logo_url,'') AS logo_url, "
            "       live_match_pinned, "
            "       COALESCE(live_match_id, 0) AS live_match_id "
            "FROM teams WHERE slug = $1 LIMIT 1";
        pqxx::result r = db_->query(sql, {slug});
        if (r.empty()) return false;
        team_id         = r[0]["id"].as<int>();
        team_name       = r[0]["name"].as<std::string>();
        logo_url        = r[0]["logo_url"].as<std::string>();
        live_pinned     = r[0]["live_match_pinned"].as<bool>();
        pinned_match_id = r[0]["live_match_id"].as<int>();
        return true;
    } catch (const std::exception& e) {
        std::cerr << "❌ loadTeamBySlug(" << slug << "): " << e.what() << std::endl;
        return false;
    }
}

// ─── Shared match JSON snippet ──────────────────────────────────────────────
// Returns a JSON *object* like:
//   {"id":42,"date":"2026-06-08","time":"19:30","status":"scheduled",
//    "home":{...},"away":{...},"venue":"...","home_score":null,"away_score":null,
//    "gameday_hidden":false,"lineup_hidden":true,"is_home":true}
// home_team_id is the slug-resolved team's id, used to compute is_home convenience flag.
std::string PublicController::buildMatchJson(int match_id, int viewing_team_id) {
    if (match_id <= 0) return "";
    try {
        std::string sql =
            "SELECT m.id, "
            "       to_char(m.match_date, 'YYYY-MM-DD') AS match_date, "
            "       to_char(m.match_time, 'HH24:MI') AS match_time, "
            "       COALESCE(ms.name, 'scheduled') AS status, "
            "       m.home_team_id, m.away_team_id, "
            "       ht.name AS home_name, COALESCE(ht.logo_url,'') AS home_logo, COALESCE(ht.slug,'') AS home_slug, "
            "       at.name AS away_name, COALESCE(at.logo_url,'') AS away_logo, COALESCE(at.slug,'') AS away_slug, "
            "       COALESCE(v.name,'') AS venue_name, COALESCE(v.address,'') AS venue_address, "
            "       m.home_score, m.away_score, "
            "       m.gameday_hidden, m.lineup_hidden "
            "FROM matches m "
            "LEFT JOIN match_statuses ms ON ms.id = m.match_status_id "
            "LEFT JOIN teams ht ON ht.id = m.home_team_id "
            "LEFT JOIN teams at ON at.id = m.away_team_id "
            "LEFT JOIN venues v ON v.id = m.venue_id "
            "WHERE m.id = $1::int";
        pqxx::result r = db_->query(sql, {std::to_string(match_id)});
        if (r.empty()) return "";
        auto row = r[0];
        int home_id = row["home_team_id"].is_null() ? 0 : row["home_team_id"].as<int>();
        std::ostringstream j;
        j << "{";
        j << "\"id\":" << row["id"].as<int>() << ",";
        j << "\"date\":\"" << escapeJSON(row["match_date"].c_str()) << "\",";
        j << "\"time\":\"" << escapeJSON(row["match_time"].c_str()) << "\",";
        j << "\"status\":\"" << escapeJSON(row["status"].c_str()) << "\",";
        j << "\"is_home\":" << ((home_id == viewing_team_id) ? "true" : "false") << ",";
        j << "\"home\":{\"id\":" << home_id
          << ",\"name\":\"" << escapeJSON(row["home_name"].c_str()) << "\""
          << ",\"logo_url\":\"" << escapeJSON(row["home_logo"].c_str()) << "\""
          << ",\"slug\":\"" << escapeJSON(row["home_slug"].c_str()) << "\"},";
        int away_id = row["away_team_id"].is_null() ? 0 : row["away_team_id"].as<int>();
        j << "\"away\":{\"id\":" << away_id
          << ",\"name\":\"" << escapeJSON(row["away_name"].c_str()) << "\""
          << ",\"logo_url\":\"" << escapeJSON(row["away_logo"].c_str()) << "\""
          << ",\"slug\":\"" << escapeJSON(row["away_slug"].c_str()) << "\"},";
        j << "\"venue\":{\"name\":\"" << escapeJSON(row["venue_name"].c_str())
          << "\",\"address\":\"" << escapeJSON(row["venue_address"].c_str()) << "\"},";
        if (row["home_score"].is_null()) j << "\"home_score\":null,";
        else                              j << "\"home_score\":" << row["home_score"].as<int>() << ",";
        if (row["away_score"].is_null()) j << "\"away_score\":null,";
        else                              j << "\"away_score\":" << row["away_score"].as<int>() << ",";
        j << "\"gameday_hidden\":" << (row["gameday_hidden"].as<bool>() ? "true" : "false") << ",";
        j << "\"lineup_hidden\":"  << (row["lineup_hidden"].as<bool>()  ? "true" : "false");
        j << "}";
        return j.str();
    } catch (const std::exception& e) {
        std::cerr << "❌ buildMatchJson(" << match_id << "): " << e.what() << std::endl;
        return "";
    }
}

// ─── GET /api/public/teams/:slug ────────────────────────────────────────────
Response PublicController::handleGetTeam(const Request& request) {
    try {
        std::string slug = extractSlugFromPath(request.getPath());
        if (slug.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                            createJSONResponse(false, "Missing team slug"));
        }
        int team_id = 0, pinned_match_id = 0;
        bool live_pinned = false;
        std::string team_name, logo_url;
        if (!loadTeamBySlug(slug, team_id, team_name, logo_url, live_pinned, pinned_match_id)) {
            return Response(HttpStatus::NOT_FOUND,
                            createJSONResponse(false, "Team not found"));
        }
        int live_match_id = resolveLiveMatchId(team_id);
        std::string match_json = buildMatchJson(live_match_id, team_id);

        std::ostringstream data;
        data << "{";
        data << "\"team\":{"
             << "\"id\":" << team_id
             << ",\"slug\":\"" << escapeJSON(slug) << "\""
             << ",\"name\":\"" << escapeJSON(team_name) << "\""
             << ",\"logo_url\":\"" << escapeJSON(logo_url) << "\""
             << ",\"live_match_pinned\":" << (live_pinned ? "true" : "false")
             << "},";
        data << "\"live_match\":" << (match_json.empty() ? "null" : match_json);
        data << "}";
        return Response(HttpStatus::OK,
                        createJSONResponse(true, "OK", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetTeam: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Internal error"));
    }
}

// ─── GET /api/public/teams/:slug/gameday ────────────────────────────────────
// Returns the 18/20 man roster (starters ∪ bench), alphabetical by last name.
// If gameday_hidden=true, returns just the count placeholder.
Response PublicController::handleGetGameday(const Request& request) {
    try {
        std::string slug = extractSlugFromPath(request.getPath());
        int team_id = 0, pinned_match_id = 0;
        bool live_pinned = false;
        std::string team_name, logo_url;
        if (!loadTeamBySlug(slug, team_id, team_name, logo_url, live_pinned, pinned_match_id)) {
            return Response(HttpStatus::NOT_FOUND,
                            createJSONResponse(false, "Team not found"));
        }
        int live_match_id = resolveLiveMatchId(team_id);
        if (live_match_id == 0) {
            std::ostringstream data;
            data << "{\"team\":{\"id\":" << team_id
                 << ",\"slug\":\"" << escapeJSON(slug) << "\""
                 << ",\"name\":\"" << escapeJSON(team_name) << "\""
                 << ",\"logo_url\":\"" << escapeJSON(logo_url) << "\"},"
                 << "\"match\":null,\"hidden\":false,\"players\":[]}";
            return Response(HttpStatus::OK,
                            createJSONResponse(true, "No live match", data.str()));
        }
        std::string match_json = buildMatchJson(live_match_id, team_id);

        // Check the visibility flag straight from the match row (cheap)
        bool hidden = false;
        {
            pqxx::result vr = db_->query(
                "SELECT gameday_hidden FROM matches WHERE id = $1::int",
                {std::to_string(live_match_id)});
            if (!vr.empty()) hidden = vr[0]["gameday_hidden"].as<bool>();
        }

        std::ostringstream players_json;
        players_json << "[";
        int player_count = 0;
        if (!hidden) {
            // Load starters + bench (NOT alternates) for this team in this match.
            // Sort alphabetically by last name, then first name.
            std::string lineup_sql =
                "SELECT p.id, p.first_name, p.last_name, "
                "       COALESCE(p.jersey_number, '') AS jersey_number, "
                "       COALESCE(pos.abbreviation, '') AS position, "
                "       ml.zone, ml.is_starter "
                "FROM match_lineups ml "
                "JOIN players p ON p.id = ml.player_id "
                "LEFT JOIN positions pos ON pos.id = ml.position_id "
                "WHERE ml.match_id = $1::int "
                "  AND ml.team_id  = $2::int "
                "  AND ml.zone IN ('starter','bench') "
                "ORDER BY LOWER(p.last_name) ASC, LOWER(p.first_name) ASC";
            pqxx::result pr = db_->query(lineup_sql,
                {std::to_string(live_match_id), std::to_string(team_id)});
            for (size_t i = 0; i < pr.size(); ++i) {
                if (i > 0) players_json << ",";
                players_json << "{"
                    << "\"id\":" << pr[i]["id"].as<int>()
                    << ",\"first_name\":\"" << escapeJSON(pr[i]["first_name"].c_str()) << "\""
                    << ",\"last_name\":\""  << escapeJSON(pr[i]["last_name"].c_str())  << "\""
                    << ",\"jersey_number\":\"" << escapeJSON(pr[i]["jersey_number"].c_str()) << "\""
                    << ",\"position\":\"" << escapeJSON(pr[i]["position"].c_str()) << "\""
                    << ",\"zone\":\"" << escapeJSON(pr[i]["zone"].c_str()) << "\""
                    << "}";
                player_count++;
            }
        } else {
            // When hidden, also fetch the count so the placeholder card can
            // still say "18 players to be announced soon"
            pqxx::result cr = db_->query(
                "SELECT COUNT(*) AS n FROM match_lineups "
                "WHERE match_id = $1::int AND team_id = $2::int "
                "  AND zone IN ('starter','bench')",
                {std::to_string(live_match_id), std::to_string(team_id)});
            if (!cr.empty()) player_count = cr[0]["n"].as<int>();
        }
        players_json << "]";

        std::ostringstream data;
        data << "{";
        data << "\"team\":{\"id\":" << team_id
             << ",\"slug\":\"" << escapeJSON(slug) << "\""
             << ",\"name\":\"" << escapeJSON(team_name) << "\""
             << ",\"logo_url\":\"" << escapeJSON(logo_url) << "\"},";
        data << "\"match\":" << (match_json.empty() ? "null" : match_json) << ",";
        data << "\"hidden\":" << (hidden ? "true" : "false") << ",";
        data << "\"player_count\":" << player_count << ",";
        data << "\"players\":" << players_json.str();
        data << "}";
        return Response(HttpStatus::OK,
                        createJSONResponse(true, "OK", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetGameday: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Internal error"));
    }
}

// ─── GET /api/public/teams/:slug/lineup ─────────────────────────────────────
// Returns starters[], bench[], formation, custom_positions.
// When lineup_hidden=true, returns the SAME structure with empty-string names
// and zeroed ids so the UI can render the layout (formation/slots) without
// revealing who is in each slot.
Response PublicController::handleGetLineup(const Request& request) {
    try {
        std::string slug = extractSlugFromPath(request.getPath());
        int team_id = 0, pinned_match_id = 0;
        bool live_pinned = false;
        std::string team_name, logo_url;
        if (!loadTeamBySlug(slug, team_id, team_name, logo_url, live_pinned, pinned_match_id)) {
            return Response(HttpStatus::NOT_FOUND,
                            createJSONResponse(false, "Team not found"));
        }
        int live_match_id = resolveLiveMatchId(team_id);
        if (live_match_id == 0) {
            std::ostringstream data;
            data << "{\"team\":{\"id\":" << team_id
                 << ",\"slug\":\"" << escapeJSON(slug) << "\""
                 << ",\"name\":\"" << escapeJSON(team_name) << "\""
                 << ",\"logo_url\":\"" << escapeJSON(logo_url) << "\"},"
                 << "\"match\":null,\"hidden\":true,"
                 << "\"starters\":[],\"bench\":[],"
                 << "\"formation_id\":null,\"custom_positions\":null,\"roster_size\":20}";
            return Response(HttpStatus::OK,
                            createJSONResponse(true, "No live match", data.str()));
        }
        std::string match_json = buildMatchJson(live_match_id, team_id);

        bool hidden = true;
        {
            pqxx::result vr = db_->query(
                "SELECT lineup_hidden FROM matches WHERE id = $1::int",
                {std::to_string(live_match_id)});
            if (!vr.empty()) hidden = vr[0]["lineup_hidden"].as<bool>();
        }

        // Pull metadata (formation, custom_positions, roster_size)
        std::string formation_id_json = "null";
        std::string custom_positions_json = "null";
        int roster_size = 20;
        try {
            pqxx::result mr = db_->query(
                "SELECT formation_id, COALESCE(custom_positions::text, '') AS custom_positions, "
                "       COALESCE(roster_size, 20) AS roster_size "
                "FROM match_lineup_metadata "
                "WHERE match_id = $1::int AND team_id = $2::int LIMIT 1",
                {std::to_string(live_match_id), std::to_string(team_id)});
            if (!mr.empty()) {
                if (!mr[0]["formation_id"].is_null())
                    formation_id_json = std::to_string(mr[0]["formation_id"].as<int>());
                std::string cp = mr[0]["custom_positions"].as<std::string>();
                if (!cp.empty()) custom_positions_json = cp;
                roster_size = mr[0]["roster_size"].as<int>();
            }
        } catch (const std::exception& e) {
            // Metadata table may not have a row yet — that's fine.
            std::cerr << "ℹ️  lineup_meta lookup: " << e.what() << std::endl;
        }

        auto buildZoneArray = [&](const char* zone) {
            std::ostringstream arr; arr << "[";
            std::string sql =
                "SELECT p.id, p.first_name, p.last_name, "
                "       COALESCE(p.jersey_number,'') AS jersey_number, "
                "       COALESCE(pos.abbreviation,'') AS position, "
                "       COALESCE(ml.slot_number, -1) AS slot_number "
                "FROM match_lineups ml "
                "JOIN players p ON p.id = ml.player_id "
                "LEFT JOIN positions pos ON pos.id = ml.position_id "
                "WHERE ml.match_id = $1::int AND ml.team_id = $2::int AND ml.zone = $3 "
                "ORDER BY ml.slot_number ASC NULLS LAST, LOWER(p.last_name) ASC";
            pqxx::result pr = db_->query(sql,
                {std::to_string(live_match_id), std::to_string(team_id), zone});
            for (size_t i = 0; i < pr.size(); ++i) {
                if (i > 0) arr << ",";
                int pid = pr[i]["id"].as<int>();
                std::string fn = pr[i]["first_name"].c_str();
                std::string ln = pr[i]["last_name"].c_str();
                std::string jn = pr[i]["jersey_number"].c_str();
                std::string ps = pr[i]["position"].c_str();
                int slot = pr[i]["slot_number"].as<int>();
                // Anonymize when hidden: keep slot/position so layout renders,
                // but null id and empty names/jersey.
                if (hidden) { pid = 0; fn = ""; ln = ""; jn = ""; }
                arr << "{"
                    << "\"id\":" << pid
                    << ",\"first_name\":\"" << escapeJSON(fn) << "\""
                    << ",\"last_name\":\""  << escapeJSON(ln) << "\""
                    << ",\"jersey_number\":\"" << escapeJSON(jn) << "\""
                    << ",\"position\":\"" << escapeJSON(ps) << "\""
                    << ",\"slot_number\":" << slot
                    << "}";
            }
            arr << "]";
            return arr.str();
        };

        std::string starters = buildZoneArray("starter");
        std::string bench    = buildZoneArray("bench");

        std::ostringstream data;
        data << "{";
        data << "\"team\":{\"id\":" << team_id
             << ",\"slug\":\"" << escapeJSON(slug) << "\""
             << ",\"name\":\"" << escapeJSON(team_name) << "\""
             << ",\"logo_url\":\"" << escapeJSON(logo_url) << "\"},";
        data << "\"match\":" << (match_json.empty() ? "null" : match_json) << ",";
        data << "\"hidden\":" << (hidden ? "true" : "false") << ",";
        data << "\"formation_id\":" << formation_id_json << ",";
        data << "\"custom_positions\":" << custom_positions_json << ",";
        data << "\"roster_size\":" << roster_size << ",";
        data << "\"starters\":" << starters << ",";
        data << "\"bench\":" << bench;
        data << "}";
        return Response(HttpStatus::OK,
                        createJSONResponse(true, "OK", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetLineup: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Internal error"));
    }
}

// ─── GET /api/public/teams/:slug/schedule ───────────────────────────────────
Response PublicController::handleGetSchedule(const Request& request) {
    try {
        std::string slug = extractSlugFromPath(request.getPath());
        int team_id = 0, pinned_match_id = 0;
        bool live_pinned = false;
        std::string team_name, logo_url;
        if (!loadTeamBySlug(slug, team_id, team_name, logo_url, live_pinned, pinned_match_id)) {
            return Response(HttpStatus::NOT_FOUND,
                            createJSONResponse(false, "Team not found"));
        }
        int live_match_id = resolveLiveMatchId(team_id);

        std::string sql =
            "SELECT m.id, "
            "       to_char(m.match_date, 'YYYY-MM-DD') AS match_date, "
            "       to_char(m.match_time, 'HH24:MI') AS match_time, "
            "       COALESCE(ms.name,'scheduled') AS status, "
            "       m.home_team_id, m.away_team_id, "
            "       ht.name AS home_name, COALESCE(ht.logo_url,'') AS home_logo, "
            "       at.name AS away_name, COALESCE(at.logo_url,'') AS away_logo, "
            "       COALESCE(v.name,'') AS venue_name, "
            "       m.home_score, m.away_score "
            "FROM matches m "
            "LEFT JOIN match_statuses ms ON ms.id = m.match_status_id "
            "LEFT JOIN teams ht ON ht.id = m.home_team_id "
            "LEFT JOIN teams at ON at.id = m.away_team_id "
            "LEFT JOIN venues v ON v.id = m.venue_id "
            "WHERE m.home_team_id = $1::int OR m.away_team_id = $1::int "
            "ORDER BY m.match_date ASC, m.match_time ASC NULLS FIRST";
        pqxx::result r = db_->query(sql, {std::to_string(team_id)});

        std::ostringstream arr; arr << "[";
        for (size_t i = 0; i < r.size(); ++i) {
            if (i > 0) arr << ",";
            int mid = r[i]["id"].as<int>();
            int home_id = r[i]["home_team_id"].is_null() ? 0 : r[i]["home_team_id"].as<int>();
            arr << "{"
                << "\"id\":" << mid
                << ",\"date\":\"" << escapeJSON(r[i]["match_date"].c_str()) << "\""
                << ",\"time\":\"" << escapeJSON(r[i]["match_time"].c_str()) << "\""
                << ",\"status\":\"" << escapeJSON(r[i]["status"].c_str()) << "\""
                << ",\"is_home\":" << ((home_id == team_id) ? "true" : "false")
                << ",\"is_live\":" << ((mid == live_match_id) ? "true" : "false")
                << ",\"home\":{\"name\":\"" << escapeJSON(r[i]["home_name"].c_str())
                    << "\",\"logo_url\":\"" << escapeJSON(r[i]["home_logo"].c_str()) << "\"}"
                << ",\"away\":{\"name\":\"" << escapeJSON(r[i]["away_name"].c_str())
                    << "\",\"logo_url\":\"" << escapeJSON(r[i]["away_logo"].c_str()) << "\"}"
                << ",\"venue\":\"" << escapeJSON(r[i]["venue_name"].c_str()) << "\"";
            if (r[i]["home_score"].is_null()) arr << ",\"home_score\":null";
            else                              arr << ",\"home_score\":" << r[i]["home_score"].as<int>();
            if (r[i]["away_score"].is_null()) arr << ",\"away_score\":null";
            else                              arr << ",\"away_score\":" << r[i]["away_score"].as<int>();
            arr << "}";
        }
        arr << "]";

        std::ostringstream data;
        data << "{";
        data << "\"team\":{\"id\":" << team_id
             << ",\"slug\":\"" << escapeJSON(slug) << "\""
             << ",\"name\":\"" << escapeJSON(team_name) << "\""
             << ",\"logo_url\":\"" << escapeJSON(logo_url) << "\"},";
        data << "\"live_match_id\":" << live_match_id << ",";
        data << "\"matches\":" << arr.str();
        data << "}";
        return Response(HttpStatus::OK,
                        createJSONResponse(true, "OK", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetSchedule: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Internal error"));
    }
}

// ─── helpers ─────────────────────────────────────────────────────────────────
std::string PublicController::extractSlugFromPath(const std::string& path) {
    // Matches /api/public/teams/<slug>[/<rest>]
    std::regex re(R"(/api/public/teams/([^/]+))");
    std::smatch m;
    if (std::regex_search(path, m, re)) return m[1].str();
    return "";
}

// ─── GET /api/public/program-copy ────────────────────────────────────────────
// The programme description the flyer QR pages, #flyers and the #leads
// "LA Program Description" chip all quote (migration 370).  No login: the
// public pages are read by families who have no account.  Only
// message_templates rows flagged is_public are served — form links already
// resolved — plus the club mailbox the copy signs off with.  Rendered by
// frontend/js/lib/program-info.js.
Response PublicController::handleGetProgramCopy(const Request& request) {
    try {
        const std::string clubId = std::to_string(WelcomeLog::kLighthouseClubId);
        pqxx::result result = db_->query(R"(
            SELECT COALESCE((SELECT json_agg(json_build_object(
                                 'kind', kind, 'tier', tier,
                                 'body', fh_fill_form_links(body, $1::int))
                               ORDER BY sort_order, id)
                        FROM message_templates
                       WHERE is_active AND is_public), '[]'::json)::text AS templates,
                   to_json(COALESCE((SELECT outreach_email FROM clubs WHERE id = $1::int), ''))::text AS em
        )", {clubId});
        std::ostringstream data;
        data << "{\"templates\":" << result[0]["templates"].as<std::string>()
             << ",\"outreach_email\":" << result[0]["em"].as<std::string>() << "}";
        return Response(HttpStatus::OK,
                        createJSONResponse(true, "Program copy", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetProgramCopy: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Database error"));
    }
}

// ─── GET /api/public/profiles ────────────────────────────────────────────────
// 📰 Marketing → Profiles landing (/profiles/): every active profile card
// (migration 5233).  No sign-in — the profile pages are public exhibits.
Response PublicController::handleListProfiles(const Request& request) {
    try {
        pqxx::result result = db_->query(R"(
            SELECT COALESCE(json_agg(json_build_object(
                       'slug', slug, 'name', name, 'kicker', kicker, 'blurb', blurb,
                       'links_label', links_label, 'thumb_url', thumb_url, 'page_url', page_url)
                     ORDER BY sort_order, id), '[]'::json)::text AS profiles
              FROM profiles WHERE is_active
        )");
        return Response(HttpStatus::OK, createJSONResponse(true, "Profiles",
                        std::string("{\"profiles\":") + result[0]["profiles"].as<std::string>() + "}"));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleListProfiles: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}

// ─── GET /api/public/profiles/:slug ──────────────────────────────────────────
// One profile with its eras, each carrying its newspaper clippings in date
// order (migration 5233).  Drawn by /exhibit/lighthouse-in-the-papers.html.
Response PublicController::handleGetProfile(const Request& request) {
    try {
        static const std::regex slugRe(R"(^[a-z0-9-]{1,60}$)");
        // Controller::getPathParam is a stub — read the slug off the path.
        static const std::regex pathRe(R"(/api/public/profiles/([^/?]+))");
        std::smatch pm;
        const std::string path = request.getPath();
        const std::string slug = std::regex_search(path, pm, pathRe) ? pm[1].str() : "";
        if (!std::regex_match(slug, slugRe)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Bad profile slug"));
        }
        pqxx::result result = db_->query(R"(
            SELECT json_build_object(
                     'slug', p.slug, 'name', p.name, 'kicker', p.kicker, 'blurb', p.blurb, 'intro', p.intro,
                     'eras', COALESCE((
                        SELECT json_agg(json_build_object(
                                 'years', e.years, 'title', e.title, 'intro', e.intro,
                                 'clippings', COALESCE((
                                    SELECT json_agg(json_build_object(
                                             'date', c.published_on, 'paper', n.name, 'page', c.page_label,
                                             'source', c.source, 'source_ref', c.source_ref,
                                             'headline', c.headline, 'summary', c.summary, 'image', c.image_path)
                                           ORDER BY c.published_on, c.id)
                                      FROM profile_clippings c JOIN publications n ON n.id = c.publication_id
                                     WHERE c.era_id = e.id), '[]'::json))
                               ORDER BY e.sort_order)
                          FROM profile_eras e WHERE e.profile_id = p.id), '[]'::json)
                   )::text AS profile
              FROM profiles p WHERE p.slug = $1 AND p.is_active
        )", {slug});
        if (result.empty()) {
            return Response(HttpStatus::NOT_FOUND, createJSONResponse(false, "No such profile"));
        }
        return Response(HttpStatus::OK, createJSONResponse(true, "Profile",
                        std::string("{\"profile\":") + result[0]["profile"].as<std::string>() + "}"));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetProfile: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}

// ─── GET /api/public/profiles/:slug/mentions[?decade=1920] ───────────────────
// 📰 Every place the profile turns up in print (migration 5234).  Without
// ?decade: counts per decade.  With it: that decade's mentions in date order,
// each linking back to its source page.
Response PublicController::handleGetProfileMentions(const Request& request) {
    try {
        static const std::regex pathRe(R"(/api/public/profiles/([a-z0-9-]{1,60})/mentions)");
        static const std::regex decadeRe(R"(^\d{4}$)");
        std::smatch pm;
        const std::string path = request.getPath();
        if (!std::regex_search(path, pm, pathRe)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Bad profile slug"));
        }
        const std::string slug = pm[1].str();
        const std::string decade = request.getQueryParam("decade");
        pqxx::result result;
        if (decade.empty()) {
            result = db_->query(R"(
                SELECT COALESCE(json_agg(json_build_object('decade', d, 'count', n) ORDER BY d NULLS LAST), '[]'::json)::text AS j
                  FROM (SELECT (m.year / 10) * 10 AS d, count(*) AS n
                          FROM profile_mentions m JOIN profiles p ON p.id = m.profile_id
                         WHERE p.slug = $1 GROUP BY 1) x
            )", {slug});
            return Response(HttpStatus::OK, createJSONResponse(true, "Mention decades",
                            std::string("{\"decades\":") + result[0]["j"].as<std::string>() + "}"));
        }
        if (!std::regex_match(decade, decadeRe)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Bad decade"));
        }
        result = db_->query(R"(
            SELECT COALESCE(json_agg(json_build_object(
                     'date', m.published_on, 'year', m.year, 'publication', pu.name, 'kind', pu.kind,
                     'page', m.page_label, 'place', m.place, 'source', m.source, 'source_ref', m.source_ref,
                     'hits', m.hits, 'snippet', m.snippet, 'clipping', c.headline)
                   ORDER BY m.year, m.published_on NULLS LAST, pu.name, m.id), '[]'::json)::text AS j
              FROM profile_mentions m
              JOIN profiles p ON p.id = m.profile_id
              JOIN publications pu ON pu.id = m.publication_id
              LEFT JOIN profile_clippings c ON c.id = m.clipping_id
             WHERE p.slug = $1 AND m.year >= $2::int AND m.year < $2::int + 10
        )", {slug, decade});
        return Response(HttpStatus::OK, createJSONResponse(true, "Mentions",
                        std::string("{\"mentions\":") + result[0]["j"].as<std::string>() + "}"));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetProfileMentions: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}

// ─── GET /api/public/holiday-theme ───────────────────────────────────────────
// 🎉 The holiday the app dresses for today (migration 1951): every theme
// live on today's date in Philadelphia, shortest window first — the app
// takes the first one's colours and shows every greeting.  ?code=<code>
// previews one theme, ?on=YYYY-MM-DD previews a day.  No sign-in: the
// public pages dress too.  Drawn by frontend/js/lib/holiday-theme.js.
Response PublicController::handleGetHolidayTheme(const Request& request) {
    try {
        static const std::regex codeRe(R"(^[a-z_]{1,40}$)");
        static const std::regex dayRe(R"(^\d{4}-\d{2}-\d{2}$)");
        const std::string code = request.getQueryParam("code");
        const std::string on   = request.getQueryParam("on");
        pqxx::result result;
        const char* cols = "json_build_object('code', code, 'name', name, 'emoji', emoji, "
                           "'greeting', greeting, 'accent', accent, 'accent2', accent2, "
                           "'decor', to_json(decor))";
        if (!code.empty() && std::regex_match(code, codeRe)) {
            result = db_->query(std::string("SELECT COALESCE(json_agg(") + cols + "), '[]'::json)::text AS themes "
                                "FROM holiday_themes WHERE code = $1", {code});
        } else {
            const bool day = !on.empty() && std::regex_match(on, dayRe);
            result = db_->query(std::string("SELECT COALESCE(json_agg(") + cols + "), '[]'::json)::text AS themes "
                                "FROM fh_holiday_themes_on(" +
                                (day ? "$1::date" : "(now() AT TIME ZONE 'America/New_York')::date") + ")",
                                day ? std::vector<std::string>{on} : std::vector<std::string>{});
        }
        const std::string data = std::string("{\"themes\":") + result[0]["themes"].as<std::string>() + "}";
        return Response(HttpStatus::OK, createJSONResponse(true, "Holiday theme", data));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetHolidayTheme: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}

// ─── POST /api/public/sms-opt-in ─────────────────────────────────────────────
// The club sign-up form on footballhome.org/sms (mig 482, 512).  Body:
// { name, email, phone?, consent: bool, consent_text }.  Every submission is
// a club_update_signups row.  The text-message box is OPTIONAL (Twilio
// rejected the campaign, error 30923, while the form would not submit
// without it): only when it is ticked — consent true, with a 10-digit
// mobile — is an sms_opt_ins row written too, the proof of opt-in the A2P
// campaign rests on, holding the wording the person ticked.  No sign-in.
Response PublicController::handlePostSmsOptIn(const Request& request) {
    nlohmann::json body;
    try {
        body = nlohmann::json::parse(request.getBody());
        if (!body.is_object()) throw std::runtime_error("not an object");
    } catch (const std::exception&) {
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "invalid JSON body"));
    }
    auto readStr = [&](const char* k) -> std::string {
        if (!body.contains(k) || !body[k].is_string()) return {};
        std::string v = body[k].get<std::string>();
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front()))) v.erase(v.begin());
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back())))  v.pop_back();
        return v;
    };
    const std::string name = readStr("name"), email = readStr("email"), phone = readStr("phone"),
                      consentText = readStr("consent_text"), linkToken = readStr("t");
    // A nudge link from #texts (mig 537): the token names the person, so
    // the consent is tied to them whatever number they typed.
    std::string linkPersonId, linkTokenId;
    if (!linkToken.empty()) {
        try {
            pqxx::result t = db_->query(
                "SELECT id, person_id FROM magic_link_tokens WHERE token_hash = $1 AND expires_at > now()",
                {fh::crypto::sha256Hex(linkToken)});
            if (!t.empty()) { linkTokenId = t[0]["id"].c_str(); linkPersonId = t[0]["person_id"].c_str(); }
        } catch (const std::exception& e) {
            std::cerr << "handlePostSmsOptIn: token lookup failed: " << e.what() << std::endl;
        }
    }
    const bool consent = body.contains("consent") && body["consent"].is_boolean() && body["consent"].get<bool>();
    std::string digits;
    for (char ch : phone) if (ch >= '0' && ch <= '9') digits.push_back(ch);
    if (digits.size() == 11 && digits[0] == '1') digits.erase(0, 1);
    static const std::regex emailRe(R"(^[^@\s]+@[^@\s]+\.[^@\s]+$)");
    if (name.empty() || name.size() > 200) return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "name required"));
    if (email.size() > 254 || !std::regex_match(email, emailRe))
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "email required"));
    if (phone.size() > 40 || consentText.size() > 2000)
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "field too long"));
    if (consent && digits.size() != 10)
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "10-digit US mobile number required for text alerts"));
    if (consent && consentText.empty())
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "consent wording required"));

    std::string ip = request.getHeader("X-Forwarded-For");
    if (ip.empty()) ip = request.getHeader("X-Real-IP");
    if (auto comma = ip.find(','); comma != std::string::npos) ip = ip.substr(0, comma);
    std::string ua = request.getHeader("User-Agent");
    if (ua.size() > 300) ua.resize(300);
    try {
        std::string optInId;
        if (consent) {
            pqxx::result o = db_->query(
                "INSERT INTO sms_opt_ins (name, phone, phone_digits, consent_text, ip, user_agent, person_id, magic_link_token_id, source) "
                "VALUES ($1, $2, $3, $4, NULLIF($5,''), NULLIF($6,''), "
                "        COALESCE(NULLIF($7,'')::int, "
                "          (SELECT pp.person_id FROM person_phones pp WHERE regexp_replace(COALESCE(pp.phone_number,''), '[^0-9]', '', 'g') IN ($3, '1' || $3) "
                "            ORDER BY pp.person_id LIMIT 1)), "
                "        NULLIF($8,'')::int, CASE WHEN $8 <> '' THEN 'link:/sms' ELSE 'web:/sms' END) "
                "RETURNING id", {name, phone, digits, consentText, ip, ua, linkPersonId, linkTokenId});
            optInId = o[0]["id"].c_str();
        }
        pqxx::result r = db_->query(
            "INSERT INTO club_update_signups (name, email, phone, sms_opt_in_id, ip, user_agent, person_id, source) "
            "VALUES ($1, $2, NULLIF($3,''), NULLIF($4,'')::int, NULLIF($5,''), NULLIF($6,''), "
            "        COALESCE(NULLIF($7,'')::int, "
            "          (SELECT pe.person_id FROM person_emails pe WHERE lower(pe.email) = lower($2) ORDER BY pe.person_id LIMIT 1)), "
            "        CASE WHEN $7 <> '' THEN 'link:/sms' ELSE 'web:/sms' END) "
            "RETURNING id", {name, email, phone, optInId, ip, ua, linkPersonId});
        std::ostringstream data;
        data << "{\"id\":" << r[0]["id"].as<long long>() << ",\"texts\":" << (consent ? "true" : "false") << "}";
        return Response(HttpStatus::OK, createJSONResponse(true, "Signed up", data.str()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handlePostSmsOptIn: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}

// ─── GET /api/public/sms-opt-in/prefill?t= ──────────────────────────────────
// The nudge link from #texts (mig 537) carries a magic-link token; the
// /sms page asks who it is for and fills the form.  Nothing is signed in
// and the token is not consumed — the same link works until it expires.
// Unknown or expired → 404 and the page shows its blank form.
Response PublicController::handleGetSmsOptInPrefill(const Request& request) {
    const std::string token = request.getQueryParam("t");
    if (token.empty() || token.size() > 200) {
        return Response(HttpStatus::NOT_FOUND, createJSONResponse(false, "no link"));
    }
    try {
        pqxx::result r = db_->query(R"SQL(
            SELECT BTRIM(COALESCE(p.first_name,'') || ' ' || COALESCE(p.last_name,'')) AS name,
                   COALESCE(p.first_name,'') AS first,
                   (SELECT e.email FROM person_emails e WHERE e.person_id = p.id
                     ORDER BY e.is_primary DESC NULLS LAST, e.id LIMIT 1) AS email,
                   COALESCE(NULLIF(t.contact,''),
                            (SELECT x.phone_number FROM person_phones x WHERE x.person_id = p.id
                               AND COALESCE(x.can_receive_sms, true)
                             ORDER BY x.is_primary DESC NULLS LAST, x.id LIMIT 1)) AS phone,
                   to_char(fh_sms_consented_at(p.id) AT TIME ZONE 'America/New_York', 'Mon DD, YYYY') AS consented_on
              FROM magic_link_tokens t JOIN persons p ON p.id = t.person_id
             WHERE t.token_hash = $1 AND t.expires_at > now())SQL", {fh::crypto::sha256Hex(token)});
        if (r.empty()) return Response(HttpStatus::NOT_FOUND, createJSONResponse(false, "unknown or expired link"));
        nlohmann::json data = {
            {"name",         r[0]["name"].c_str()},
            {"first",        r[0]["first"].c_str()},
            {"email",        r[0]["email"].is_null() ? "" : r[0]["email"].c_str()},
            {"phone",        r[0]["phone"].is_null() ? "" : r[0]["phone"].c_str()},
            {"consented_on", r[0]["consented_on"].is_null() ? nlohmann::json(nullptr) : nlohmann::json(r[0]["consented_on"].c_str())},
        };
        return Response(HttpStatus::OK, createJSONResponse(true, "ok", data.dump()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetSmsOptInPrefill: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}

// ─── Twilio webhooks (mig 540) ───────────────────────────────────────────────
// Owner 2026-10-07: "we need to track it all".  Twilio POSTs a form
// (application/x-www-form-urlencoded) and signs it: X-Twilio-Signature =
// base64(HMAC-SHA1(auth token, url + every param key+value sorted by key)).
// The url is the one configured on the number / messaging service —
// publicBaseUrl() + the path here.  An unsigned or mis-signed request is
// 403 and writes nothing.
namespace {

std::map<std::string, std::string> parseForm(const std::string& body) {
    auto decode = [](const std::string& in) {
        std::string out;
        for (size_t i = 0; i < in.size(); ++i) {
            if (in[i] == '+') out.push_back(' ');
            else if (in[i] == '%' && i + 2 < in.size() && std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
                     std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
                out.push_back(static_cast<char>(std::stoi(in.substr(i + 1, 2), nullptr, 16)));
                i += 2;
            } else out.push_back(in[i]);
        }
        return out;
    };
    std::map<std::string, std::string> form;
    size_t start = 0;
    while (start <= body.size()) {
        size_t amp = body.find('&', start);
        if (amp == std::string::npos) amp = body.size();
        const std::string pair = body.substr(start, amp - start);
        if (!pair.empty()) {
            const size_t eq = pair.find('=');
            if (eq == std::string::npos) form[decode(pair)] = "";
            else form[decode(pair.substr(0, eq))] = decode(pair.substr(eq + 1));
        }
        start = amp + 1;
    }
    return form;
}

std::string tenDigits(const std::string& e164) {
    std::string d;
    for (unsigned char c : e164) if (std::isdigit(c)) d.push_back(static_cast<char>(c));
    if (d.size() == 11 && d[0] == '1') d.erase(0, 1);
    return d;
}

std::string upperTrim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))  s.pop_back();
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

const char* kTwiml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Response></Response>";

}  // namespace

bool PublicController::twilioSignatureOk(const Request& request, const std::map<std::string, std::string>& form) {
    const char* tok = std::getenv("TWILIO_AUTH_TOKEN");
    if (!tok || !*tok) return false;
    const std::string given = request.getHeader("X-Twilio-Signature");
    if (given.empty()) return false;
    std::string data = MagicLinkService::publicBaseUrl() + request.getPath();
    for (const auto& kv : form) data += kv.first + kv.second;   // std::map = sorted by key
    const std::string expect = fh::crypto::base64Encode(fh::crypto::hmacSha1(tok, data));
    if (expect.size() != given.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < expect.size(); ++i) diff |= static_cast<unsigned char>(expect[i] ^ given[i]);
    return diff == 0;
}

// POST /api/public/twilio/sms-inbound — every text sent to the club
// number: an sms_messages row; STOP (Twilio's OptOutType, or the keyword)
// is an sms_opt_outs row, START / UNSTOP / YES a fresh sms_opt_ins row
// (source keyword:START, the text itself as the consent).  Twilio's own
// opt-out management sends the confirmation replies; we answer with an
// empty TwiML so nothing else goes back.
Response PublicController::handleTwilioSmsInbound(const Request& request) {
    const auto form = parseForm(request.getBody());
    if (!twilioSignatureOk(request, form)) {
        std::cerr << "❌ twilio/sms-inbound: bad signature" << std::endl;
        return Response(HttpStatus::FORBIDDEN, "forbidden");
    }
    auto f = [&](const char* k) { auto it = form.find(k); return it == form.end() ? std::string{} : it->second; };
    const std::string sid = f("MessageSid"), from = f("From"), to = f("To"), body = f("Body");
    const std::string digits = tenDigits(from);
    std::string optOut = upperTrim(f("OptOutType"));
    if (optOut.empty()) {
        static const std::set<std::string> stops  = {"STOP", "STOPALL", "UNSUBSCRIBE", "CANCEL", "END", "QUIT"};
        static const std::set<std::string> starts = {"START", "UNSTOP", "YES"};
        const std::string word = upperTrim(body);
        if (stops.count(word)) optOut = "STOP";
        else if (starts.count(word)) optOut = "START";
        else if (word == "HELP" || word == "INFO") optOut = "HELP";
    }
    nlohmann::json raw = nlohmann::json::object();
    for (const auto& kv : form) raw[kv.first] = kv.second;
    try {
        pqxx::result m = db_->query(
            "INSERT INTO sms_messages (direction, message_sid, from_number, to_number, body, status, opt_out_type, person_id, raw) "
            "VALUES ('in', NULLIF($1,''), $2, $3, $4, 'received', NULLIF($5,''), fh_person_by_phone($6), $7::jsonb) "
            "ON CONFLICT (message_sid) DO UPDATE SET updated_at = now() "
            "RETURNING id, person_id, (xmax = 0) AS inserted",
            {sid, from, to, body, optOut, digits, raw.dump()});
        const std::string msgId = m.empty() ? "" : m[0]["id"].c_str();
        // 📩 A reply reaches a person (mig 649): forwarded from the club
        // number to everyone in sms_reply_forward_to.  First delivery only
        // — Twilio retries a webhook, and a retry must not forward twice.
        // Keywords and texts from a forward recipient are left out by
        // fh_sms_reply_forwards.
        if (!msgId.empty() && optOut.empty() && m[0]["inserted"].as<bool>()) {
            try {
                MessageCopy copy;
                for (const auto& f : db_->query("SELECT to_phone, from_label, body FROM fh_sms_reply_forwards($1::bigint)", {msgId})) {
                    const auto msg = copy.render("club_sms", "reply_forward",
                        {{"from", f["from_label"].c_str()}, {"body", f["body"].c_str()}});
                    if (!msg.ok()) break;
                    TwilioService::getInstance().sendSms(TwilioService::normalizeUs(f["to_phone"].c_str()),
                                                         copy.clubSms(msg.body), "reply_forward");
                }
            } catch (const std::exception& e) {
                std::cerr << "❌ twilio/sms-inbound forward: " << e.what() << std::endl;
            }
        }
        if (optOut == "STOP" && digits.size() == 10) {
            db_->query("INSERT INTO sms_opt_outs (phone_digits, person_id, sms_message_id, keyword) "
                       "VALUES ($1, fh_person_by_phone($1), NULLIF($2,'')::bigint, $3)",
                       {digits, msgId, upperTrim(body).substr(0, 40)});
        } else if (optOut == "START" && digits.size() == 10) {
            db_->query("INSERT INTO sms_opt_ins (name, phone, phone_digits, consent_text, source, person_id) "
                       "SELECT COALESCE(BTRIM(COALESCE(p.first_name,'') || ' ' || COALESCE(p.last_name,'')), ''), $2, $1, $3, 'keyword:START', p.id "
                       "  FROM (SELECT fh_person_by_phone($1) AS id) x LEFT JOIN persons p ON p.id = x.id",
                       {digits, from, body.substr(0, 200)});
        }
        std::cout << "📲 sms in from " << from << (optOut.empty() ? "" : " [" + optOut + "]") << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "❌ twilio/sms-inbound: " << e.what() << std::endl;
    }
    Response r(HttpStatus::OK, kTwiml);
    r.setHeader("Content-Type", "text/xml; charset=utf-8");
    return r;
}

// POST /api/public/twilio/sms-status — Twilio's delivery report for a text
// the backend sent (StatusCallback on every send): status + error code
// onto the sms_messages row.
Response PublicController::handleTwilioSmsStatus(const Request& request) {
    const auto form = parseForm(request.getBody());
    if (!twilioSignatureOk(request, form)) {
        std::cerr << "❌ twilio/sms-status: bad signature" << std::endl;
        return Response(HttpStatus::FORBIDDEN, "forbidden");
    }
    auto f = [&](const char* k) { auto it = form.find(k); return it == form.end() ? std::string{} : it->second; };
    const std::string sid = f("MessageSid"), status = f("MessageStatus"), err = f("ErrorCode");
    try {
        if (!sid.empty()) {
            db_->query("INSERT INTO sms_messages (direction, message_sid, from_number, to_number, body, status, error_code, person_id) "
                       "VALUES ('out', $1, $3, $4, '', $2, NULLIF($5,''), fh_person_by_phone($6)) "
                       "ON CONFLICT (message_sid) DO UPDATE SET status = EXCLUDED.status, "
                       "    error_code = COALESCE(EXCLUDED.error_code, sms_messages.error_code), updated_at = now()",
                       {sid, status, f("From"), f("To"), err, tenDigits(f("To"))});
        }
    } catch (const std::exception& e) {
        std::cerr << "❌ twilio/sms-status: " << e.what() << std::endl;
    }
    return Response(HttpStatus::OK, "");
}

// ─── GET /api/public/roll-call?k=<slug> ──────────────────────────────────────
// The live roll call card (mig 544): the released games of the link's
// teams with who is Going / Not Going and, under the section's rule,
// who has not answered or just how many.  No sign-in; the slug is the
// only key.  Every open is counted.
Response PublicController::handleGetRollCall(const Request& request) {
    const std::string slug = request.getQueryParam("k");
    if (slug.empty() || slug.size() > 64) return Response(HttpStatus::NOT_FOUND, createJSONResponse(false, "no card"));
    try {
        RsvpBoard board;
        long long eventId = 0;
        try { eventId = std::stoll(request.getQueryParam("e")); } catch (...) {}
        const bool more = request.getQueryParam("more") == "1";   // reminder link: this one first, then the rest
        nlohmann::json card = board.rollCallCard(slug, true, eventId, more);
        if (card.is_null()) return Response(HttpStatus::NOT_FOUND, createJSONResponse(false, "no card"));
        return Response(HttpStatus::OK, createJSONResponse(true, "ok", card.dump()));
    } catch (const std::exception& e) {
        std::cerr << "❌ handleGetRollCall: " << e.what() << std::endl;
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Database error"));
    }
}
