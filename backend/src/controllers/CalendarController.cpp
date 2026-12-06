#include "CalendarController.h"
#include "JobsController.h"
#include "../models/ClubLogoSearch.h"

#include "../core/Crypto.h"
#include "../core/HttpClient.h"
#include "../database/Database.h"
#include "../models/EventAccess.h"
#include "../models/NoticeBoard.h"
#include "../models/MessageCopy.h"
#include "../models/WelcomeLog.h"
#include "../services/MagicLinkService.h"
#include "../services/LeagueFixtureSync.h"
#include "../services/SessionService.h"
#include "../services/TwilioService.h"
#include "../third_party/json.hpp"

#include <map>
#include <algorithm>
#include <ctime>
#include <chrono>
#include <mutex>
#include <cctype>
#include <cstdio>
#include <exception>
#include <iostream>
#include <optional>
#include <regex>
#include <algorithm>
#include "../core/BackgroundSync.h"

namespace {
// Oldest last pull of the Google calendars (gcal-sync.js stamps it), ISO UTC.
std::string gcalSyncedAt() {
    try {
        auto r = Database::getInstance()->query(
            "SELECT COALESCE(to_char(MIN(last_synced_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'), '') AS at FROM gcal_calendars");
        return r.empty() ? std::string() : std::string(r[0]["at"].c_str());
    } catch (const std::exception& e) { std::cerr << "[gcal-status] " << e.what() << std::endl; return ""; }
}
} // namespace
#include <string>
#include <set>
#include <sstream>
#include <vector>

using nlohmann::json;

namespace {

Response jsonError(HttpStatus s, const std::string& msg) {
    json body = {{"error", msg}};
    Response r(s, body.dump());
    r.setHeader("Content-Type", "application/json; charset=utf-8");
    return r;
}

Response jsonOk(const json& body) {
    Response r(HttpStatus::OK, body.dump());
    r.setHeader("Content-Type", "application/json; charset=utf-8");
    return r;
}

// Small helper for pqxx::field → json.  pqxx exposes is_null() +
// c_str() for text; we let nlohmann::json infer types from the
// SELECT projection.
json textOrNull(const pqxx::row& row, const char* col) {
    const auto& f = row[col];
    if (f.is_null()) return nullptr;
    return f.c_str();
}

// A ::text jsonb array column → json array ([] when NULL or unparseable).
json parseJsonArray(const pqxx::row& row, const char* col) {
    const auto& f = row[col];
    if (f.is_null()) return json::array();
    try {
        auto j = json::parse(f.c_str());
        return j.is_array() ? j : json::array();
    } catch (...) { return json::array(); }
}

json boolOrNull(const pqxx::row& row, const char* col) {
    const auto& f = row[col];
    if (f.is_null()) return nullptr;
    return f.as<bool>();
}

json longLongOrNull(const pqxx::row& row, const char* col) {
    const auto& f = row[col];
    if (f.is_null()) return nullptr;
    return f.as<long long>();
}

// ── Tag audit (2026-08-28) ──────────────────────────────────────────
// gcal-classify.js is forgiving by design: a description missing its
// Type: line still classifies, because the classifier infers kind from
// the resolved team aliases ("any team is pickup → kind=pickup").  That
// guess is invisible and occasionally wrong — tag a PRACTICE with
// `Team: …, Pickup` and it silently becomes a pickup event.  Rather
// than let ops find out from a confused player, we re-read the tag DSL
// here and hand the admin calendar a list of what a description is
// missing, naming the variable to add.  Read-only: this changes nothing
// about how the event classified, it only reports.
//
// Deliberately NOT enforcement.  Refusing to classify an under-tagged
// event would blank it out of everyone's calendar to punish a typo.
// Flag it, name the missing var, let a human fix the description.

// Mirror of jsNormAlias() in scripts/gcal-classify.js and migration
// 121's gcal_norm_alias() — lowercase, non-alphanumerics to spaces,
// collapse runs, trim.  All three must agree or the audit will report
// pairs that actually resolve fine.
std::string normAlias(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    bool prevSpace = true;              // leading spaces collapse away
    for (unsigned char c : in) {
        const char lc = static_cast<char>(std::tolower(c));
        const bool alnum = (lc >= 'a' && lc <= 'z') || (lc >= '0' && lc <= '9');
        if (alnum) { out.push_back(lc); prevSpace = false; }
        else if (!prevSpace) { out.push_back(' '); prevSpace = true; }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// Collect the values of one `Tag:` line out of a gcal description.
// Values are comma-separated on a line and the tag may repeat across
// lines; both forms accumulate, matching the classifier.
std::vector<std::string> tagValues(const std::string& desc, const std::string& tag) {
    std::vector<std::string> out;
    const std::string needle = normAlias(tag);
    std::istringstream lines(desc);
    std::string line;
    while (std::getline(lines, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        if (normAlias(line.substr(0, colon)) != needle) continue;
        std::string rest = line.substr(colon + 1);
        std::string cur;
        std::istringstream vals(rest);
        while (std::getline(vals, cur, ',')) {
            const std::string v = normAlias(cur);
            if (!v.empty()) out.push_back(v);
        }
    }
    return out;
}

// What is this description missing?  Empty vector == fully tagged.
// `aliases` is the gcal_team_aliases set as "club|team" keys.
// The kind an event title names, as gcal titles are written ("Soccer Game
// APSL at …", "Soccer Practice U9-U10"), or "" when the title names none.
std::string titleKind(const std::string& summary) {
    std::string t = summary;
    std::transform(t.begin(), t.end(), t.begin(), [](unsigned char c) { return std::tolower(c); });
    auto has = [&](const char* w) {
        const std::string word(w);
        for (size_t at = t.find(word); at != std::string::npos; at = t.find(word, at + 1)) {
            const bool l = at == 0 || !std::isalnum(static_cast<unsigned char>(t[at - 1]));
            const size_t e = at + word.size();
            const bool r = e >= t.size() || !std::isalnum(static_cast<unsigned char>(t[e]));
            if (l && r) return true;
        }
        return false;
    };
    if (has("pickup") || has("pick-up")) return "pickup";
    if (has("practice") || has("training")) return "practice";
    if (has("game") || has("match")) return "match";
    if (has("meeting")) return "meeting";
    if (has("camp")) return "camp";
    return "";
}

std::vector<std::string> auditTags(const std::string& desc,
                                   const std::set<std::string>& aliases,
                                   bool checkPairs,
                                   const std::string& summary = "",
                                   const std::string& kind = "") {
    std::vector<std::string> issues;
    if (desc.empty()) return issues;

    const auto teams = tagValues(desc, "team");
    const auto clubs = tagValues(desc, "club");
    auto kinds       = tagValues(desc, "type");
    if (kinds.empty()) kinds = tagValues(desc, "kind");

    // An event with no Team: at all is the pre-existing "unclassified"
    // case the admin calendar already surfaces on its own — don't
    // double-report it here as four separate missing variables.
    if (teams.empty() && clubs.empty()) return issues;

    if (teams.empty()) {
        issues.push_back("Missing `Team:` — Club: alone attaches no roster, "
                         "so nobody is RSVP-eligible for this event.");
    }
    if (clubs.empty()) {
        issues.push_back("Missing `Club:` — Team: values only resolve as a "
                         "(Club, Team) pair, so none of them attach.");
    }
    // No Type: is only worth a warning when the guess may be wrong: the
    // title names a different kind, or names none to check against.  A
    // "Soccer Game …" the classifier already made a match is fine (owner
    // 11/27 "i like to get rid of warning messages but i like them to warn
    // if somethnig wrong").
    const std::string named = titleKind(summary);
    if (kinds.empty() && !kind.empty() && !named.empty() && named != kind) {
        issues.push_back("Missing `Type:` — the title says " + named + " but it is being "
                         "treated as a " + kind + " (guessed from the team names). Add `Type: "
                         + std::string(1, static_cast<char>(std::toupper(named[0]))) + named.substr(1)
                         + "` (or the right one) to fix it.");
    } else if (kinds.empty() && named.empty()) {
        issues.push_back("Missing `Type:` — kind is being GUESSED from the "
                         "team names. Add `Type: Practice` (or Pickup / Match / "
                         "Meeting / Camp / Other / Barn Night) to make it explicit.");
    }
    // Cross-product every (club, team) exactly as the classifier does,
    // and name any pair that has no gcal_team_aliases row — those
    // silently attach no team instead of erroring.
    // Report a `Team:` value only when NO club on this event resolves
    // it — i.e. it genuinely attaches no roster.  Checking pair-by-pair
    // instead looks correct and is useless in practice: the youth
    // practices are tagged `Club: Boys, Girls`, there is no `girls`
    // alias, and the girls are rostered on the boys-named teams anyway,
    // so every one of those events would carry a warning about a
    // redundant tag that breaks nothing.  Half the calendar lighting up
    // for a non-problem is how a warning gets trained into wallpaper.
    if (checkPairs) {
        for (const auto& t : teams) {
            bool resolvedByAnyClub = false;
            for (const auto& c : clubs) {
                if (aliases.count(c + "|" + t)) { resolvedByAnyClub = true; break; }
            }
            if (resolvedByAnyClub) continue;
            issues.push_back("`Team: " + t + "` matches no team for any Club: on "
                             "this event — no roster attaches for it, so nobody "
                             "becomes RSVP-eligible through it. Fix the spelling "
                             "or add the alias.");
        }
    }
    return issues;
}

std::string urlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+') { out.push_back(' '); continue; }
        if (c == '%' && i + 2 < s.size()) {
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return 10 + (h - 'a');
                if (h >= 'A' && h <= 'F') return 10 + (h - 'A');
                return -1;
            };
            int hi = hex(s[i + 1]);
            int lo = hex(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(c);
    }
    return out;
}

// ─── Optional session resolution ────────────────────────────────────
//
// The read endpoint is intentionally public (see header) but we want
// to enrich the response with the caller's own RSVP when a session is
// present.  This helper mirrors MyController::requireSession's dual
// path (Bearer JWT first, then fh_sess cookie) but returns 0 on any
// failure instead of a 401 — the caller decides what to do with an
// anonymous request.
long long personIdFromJwtPayload(const std::string& payloadJson) {
    const std::string needle = "\"userId\":\"";
    auto pos = payloadJson.find(needle);
    if (pos == std::string::npos) return 0;
    pos += needle.size();
    auto end = payloadJson.find('"', pos);
    if (end == std::string::npos) return 0;
    const std::string userIdStr = payloadJson.substr(pos, end - pos);
    if (userIdStr.empty()) return 0;

    try {
        auto* db = Database::getInstance();
        auto r = db->query(
            "SELECT person_id FROM users WHERE id = $1::int LIMIT 1",
            {userIdStr});
        if (r.empty() || r[0]["person_id"].is_null()) return 0;
        return r[0]["person_id"].as<long long>();
    } catch (...) {
        return 0;
    }
}

long long resolveOptionalPersonId(const Request& request) {
    // Prefer Bearer JWT for the same "current tab intent" reason
    // MyController documents at length — a stale cookie must not
    // shadow a fresh login.
    const std::string authHeader = request.getHeader("Authorization");
    if (authHeader.size() > 7 && authHeader.substr(0, 7) == "Bearer ") {
        const std::string token = authHeader.substr(7);
        std::string payloadJson;
        if (fh::crypto::verifyJwtHS256(token, &payloadJson)) {
            const long long personId = personIdFromJwtPayload(payloadJson);
            if (personId > 0) return personId;
        }
    }
    const std::string cookie  = request.getHeader("Cookie");
    const std::string sessVal = SessionService::parseCookieValue(
        cookie, SessionService::kCookieName);
    if (sessVal.empty()) return 0;
    auto resolved = SessionService::getInstance().requireSession(sessVal);
    if (!resolved) return 0;
    return resolved->personId;
}

// ─── View-as / impersonation ────────────────────────────────────────
//
// Mirrors MyController::applyImpersonation.  Read endpoints (upcoming)
// let an admin pass `?asPersonId=N` to render as person N.  Writes
// deliberately do NOT — an admin viewing as a player must not be able
// to accidentally RSVP as that player.
//
// Returns std::nullopt on success (with *effective updated).  Returns
// a populated Response (403 / 404 / 500) on any failure the caller
// must surface unchanged.
std::optional<Response> applyImpersonation(const Request& request,
                                            long long authPersonId,
                                            long long* effectivePersonId) {
    *effectivePersonId = authPersonId;
    const std::string q = request.getQueryParam("asPersonId");
    if (q.empty()) return std::nullopt;
    long long target = 0;
    try { target = std::stoll(q); } catch (...) { target = 0; }
    if (target <= 0 || target == authPersonId) return std::nullopt;

    auto* db = Database::getInstance();
    try {
        auto isAdmin = db->query(
            "SELECT 1 FROM admins a JOIN users u ON u.id = a.user_id "
            " WHERE u.person_id = $1::int LIMIT 1",
            {std::to_string(authPersonId)});
        if (isAdmin.empty()) {
            return jsonError(HttpStatus::FORBIDDEN,
                              "only admins may use view-as");
        }
        auto exists = db->query(
            "SELECT 1 FROM persons WHERE id = $1::int LIMIT 1",
            {std::to_string(target)});
        if (exists.empty()) {
            return jsonError(HttpStatus::NOT_FOUND,
                              "view-as target person not found");
        }
    } catch (const std::exception& e) {
        std::cerr << "[CalendarController::applyImpersonation] "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR,
                          "view-as check failed");
    }
    *effectivePersonId = target;
    return std::nullopt;
}

// Write endpoints (POST /api/calendar/rsvp) MUST reject anonymous
// callers with a 401 — different behaviour from the read path.
struct SessionGate {
    long long                 personId = 0;
    std::optional<Response>   error;
};

SessionGate requireSession(const Request& request) {
    const long long personId = resolveOptionalPersonId(request);
    if (personId > 0) return {personId, std::nullopt};

    // Distinguish "no credentials at all" from "credentials present
    // but invalid" — matches MyController's 401 body strings so the
    // frontend session-expiry handler picks up both flavours.
    const std::string authHeader = request.getHeader("Authorization");
    const bool hasBearer = authHeader.size() > 7 &&
                           authHeader.substr(0, 7) == "Bearer ";
    const std::string cookie  = request.getHeader("Cookie");
    const std::string sessVal = SessionService::parseCookieValue(
        cookie, SessionService::kCookieName);
    const bool present = hasBearer || !sessVal.empty();
    return {0, jsonError(HttpStatus::UNAUTHORIZED,
                         present ? "Session expired" : "Not signed in")};
}

// JSON body helpers — same shape MyController / EventRsvpController use.
std::optional<long long> jsonInt(const json& j, const char* key) {
    if (!j.contains(key) || j[key].is_null()) return std::nullopt;
    if (j[key].is_number_integer())  return j[key].get<long long>();
    if (j[key].is_number_unsigned()) return static_cast<long long>(j[key].get<unsigned long long>());
    if (j[key].is_number_float())    return static_cast<long long>(j[key].get<double>());
    if (j[key].is_string()) {
        try { return std::stoll(j[key].get<std::string>()); }
        catch (...) { return std::nullopt; }
    }
    return std::nullopt;
}

std::string jsonStr(const json& j, const char* key) {
    if (!j.contains(key) || j[key].is_null()) return {};
    if (j[key].is_string()) return j[key].get<std::string>();
    return j[key].dump();
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Pulls the numeric fh_event_id out of
// ".../calendar/events/<id>/attendance" — Router matches :params by
// segment but doesn't expose them on Request, so we parse the path
// ourselves, same approach as EventRsvpController's trailingSegment.
long long extractEventIdFromAttendancePath(const std::string& path) {
    const std::string marker = "/calendar/events/";
    auto pos = path.find(marker);
    if (pos == std::string::npos) return 0;
    auto start = pos + marker.size();
    // No trailing segment is the single-event route itself
    // (GET /calendar/events/:fhEventId).
    auto end = path.find('/', start);
    if (end == std::string::npos) end = path.size();
    try { return std::stoll(path.substr(start, end - start)); }
    catch (...) { return 0; }
}

// Resolves users.id for a person, for the marked_by_user_id audit FK.
// NULL when the person has no users row. Mirrors
// EventRsvpController::resolveChangedByUserId.
std::string resolveUserId(Database* db, long long personId) {
    auto row = db->query(
        "SELECT id FROM users WHERE person_id = $1::int LIMIT 1",
        {std::to_string(personId)});
    if (row.empty() || row[0]["id"].is_null()) return {};
    return std::to_string(row[0]["id"].as<long long>());
}

// "Coach of this event or admin" lives in EventAccess (models/EventAccess.h,
// mig 1362 fh_event_viewer_tier) — the one permission answer for every gate.

// Shared by handlePostRsvp and handleDeleteRsvp: does the underlying
// gcal event still exist/isn't cancelled, and is the RSVP window open?
// Returns an error Response when the write should be rejected,
// std::nullopt when it's fine to proceed.
std::optional<Response> checkRsvpWindowOpen(Database* db, long long fhEventId) {
    auto checkRows = db->query(
        "SELECT fe.id, "
        "       ge.deleted_at IS NOT NULL AS gcal_tombstoned, "
        "       ge.status = 'cancelled'   AS gcal_cancelled, "
        // Derived from the release rule (migration 335), not the stored column.
        "       fh_event_rsvps_open_at(fe.id) AS rsvps_open_at, "
        "       (fh_event_rsvps_open_at(fe.id) IS NULL "
        "        OR fh_event_rsvps_open_at(fe.id) <= now()) AS rsvps_open_now, "
        "       to_char(fh_event_rsvps_open_at(fe.id) AT TIME ZONE 'UTC', "
        "               'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS rsvps_open_at_iso "
        "  FROM fh_events   fe "
        "  JOIN gcal_events ge ON ge.id = fe.gcal_event_id "
        " WHERE fe.id = $1::bigint",
        {std::to_string(fhEventId)});

    if (checkRows.empty()) {
        return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
    }
    const auto& c = checkRows[0];
    if (c["gcal_tombstoned"].as<bool>() || c["gcal_cancelled"].as<bool>()) {
        return jsonError(HttpStatus::NOT_FOUND,
                         "event is cancelled or removed from Google Calendar");
    }
    if (!c["rsvps_open_now"].as<bool>()) {
        json err = {
            {"error",         "RSVP window not open yet"},
            {"rsvps_open_at", c["rsvps_open_at_iso"].is_null()
                                 ? json(nullptr)
                                 : json(c["rsvps_open_at_iso"].as<std::string>())},
        };
        Response r(HttpStatus::CONFLICT, err.dump());
        r.setHeader("Content-Type", "application/json; charset=utf-8");
        return r;
    }
    return std::nullopt;
}

// Resolves which person_id an RSVP write (POST or DELETE) should
// target, and whether callerPersonId may write it. Three ways in:
//   - no target requested → caller writes for themselves, and must
//     hold an active (non-suspended) roster/coach spot on one of the
//     event's teams.
//   - target requested and it IS the caller → same as above.
//   - target requested and it is the caller's own child
//     (persons.parent_person_id) → caller may write it on the child's
//     behalf, keyed to the CHILD's person_id, provided the child holds
//     that same active roster spot. A parent can never write for
//     anyone who isn't their own child.
// A club admin always passes, for any target, without a roster check.
std::optional<Response> resolveRsvpTarget(Database* db,
                                           long long callerPersonId,
                                           std::optional<long long> requestedPersonId,
                                           long long fhEventId,
                                           long long* outTargetPersonId) {
    const long long targetPersonId = requestedPersonId.value_or(callerPersonId);

    auto rows = db->query(
        "SELECT "
        "  (SELECT COUNT(*)::int FROM fh_event_teams "
        "     WHERE fh_event_id = $1::bigint) AS team_count, "
        "  EXISTS (SELECT 1 FROM admins a JOIN users u ON u.id = a.user_id "
        "          WHERE u.person_id = $2::int) AS is_admin, "
        "  ($2::int = $3::int OR EXISTS ("
        "      SELECT 1 FROM persons "
        "       WHERE id = $3::int AND fh_is_guardian($2::int, id)"
        "  )) AS may_act_for_target, "
        "  (EXISTS ("
        "    SELECT 1 FROM fh_event_teams fet "
        "    WHERE fet.fh_event_id = $1::bigint "
        "      AND ("
        "        EXISTS ("
        "          SELECT 1 FROM team_persons tp "
        "          WHERE tp.team_id = fet.team_id "
        "            AND tp.person_id = $3::int "
        "            AND tp.removed_at IS NULL "
        // Call-up-gated team (mig 605): rostered-but-uninvited may not
        // RSVP; the fh_event_invited branch below is their door.
        "            AND fh_roster_row_grants(tp.team_id, tp.invite_only, $1::bigint) "
        "        )"
        "        OR EXISTS ("
        "          SELECT 1 FROM team_coaches tc "
        "          JOIN coaches co ON co.id = tc.coach_id "
        "          WHERE tc.team_id = fet.team_id AND tc.ended_at IS NULL "
        "            AND co.person_id = $3::int"
        // Coach schedule (mig 955): a coach answers only the practices
        // on their days — the same rule that hides the rest from #my.
        "            AND NOT fh_coach_off_schedule(co.person_id, tc.team_id, $1::bigint)"
        "        )"
        "      )"
        "  ) "
        // Invited (fh_event_invites, migration 355): a call-up or
        // play-down the coach explicitly invited may RSVP like a
        // rostered player. Age-eligibility alone (fh_event_callups)
        // no longer opens the door — owner, 2026-09-12/13.
        "  OR fh_event_invited($1::bigint, $3::int)"
        // 🔁 Covering it for another coach (mig 1640) — a coach on it.
        "  OR fh_event_covering($1::bigint, $3::int)"
        // 🙋 A volunteer whose job covers it (mig 5395: Physio / Streaming).
        "  OR fh_event_volunteering($1::bigint, $3::int)) AS target_on_roster, "
        // ⛔ Suspended for this game (mig 1077): sees it, cannot answer it —
        // nobody answers for him, admins included.
        "  fh_event_suspension($1::bigint, $3::int) AS suspension",
        {std::to_string(fhEventId), std::to_string(callerPersonId), std::to_string(targetPersonId)});

    if (rows.empty()) {
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR,
                         "eligibility check returned no row");
    }
    const auto& row = rows[0];
    const int teamCount = row["team_count"].as<int>();
    if (teamCount == 0) {
        return jsonError(HttpStatus::FORBIDDEN,
                         "This event has no roster attached yet — "
                         "ops needs to add Team:/Club: tags to the "
                         "Google Calendar description.");
    }
    const bool isAdmin         = row["is_admin"].as<bool>();
    const bool mayActForTarget = row["may_act_for_target"].as<bool>();
    if (!isAdmin && !mayActForTarget) {
        return jsonError(HttpStatus::FORBIDDEN,
                         "You can only RSVP for yourself or your own child.");
    }
    if (!isAdmin && !row["target_on_roster"].as<bool>()) {
        return jsonError(HttpStatus::FORBIDDEN,
                         requestedPersonId.has_value()
                             ? "That player is not on the roster for this event."
                             : "You are not on the roster for this event.");
    }
    if (!row["suspension"].is_null()) {
        MessageCopy copy;
        const auto msg = copy.render("suspended", "refused", {});
        return jsonError(HttpStatus::FORBIDDEN, msg.ok() ? msg.body : std::string("Suspended for this game."));
    }
    *outTargetPersonId = targetPersonId;
    return std::nullopt;
}

}  // namespace

CalendarController::CalendarController() = default;

void CalendarController::registerRoutes(Router& router, const std::string& prefix) {
    std::cout << "Registering calendar routes with prefix: " << prefix << std::endl;

    router.get(prefix + "/calendar/upcoming", [this](const Request& req) {
        return this->handleGetUpcoming(req);
    });
    // POST /api/calendar/gcal-refresh — ask the host to pull Google Calendar
    // now (owner 2026-11-03: "i don't want to slow the load down … fire in
    // background and load from db").  #my, Event Center and Game Center
    // call it fire-and-forget on open and keep rendering from the DB.  It
    // only touches database/data/run/gcal-sync.request; the host's user
    // systemd gcal-refresh.path sees the change and runs gcal-sync.js +
    // gcal-classify.js (scripts/systemd/).  At most once a minute however
    // many screens open; any signed-in person may ask.
    router.post(prefix + "/calendar/gcal-refresh", [this](const Request& req) {
        if (resolveOptionalPersonId(req) <= 0) return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
        static std::mutex mu;
        static std::chrono::steady_clock::time_point last{};
        bool queued = false;
        {
            std::lock_guard<std::mutex> lock(mu);
            const auto now = std::chrono::steady_clock::now();
            if (last.time_since_epoch().count() == 0 || now - last >= std::chrono::seconds(60)) {
                if (FILE* f = std::fopen("/app/database/data/run/gcal-sync.request", "w")) {
                    std::fprintf(f, "%lld\n", (long long)std::time(nullptr));
                    std::fclose(f);
                    last = now;
                    queued = true;
                } else {
                    std::cerr << "[gcal-refresh] cannot write the request file" << std::endl;
                }
            }
        }
        // 🟢🟡🔴 the sync line (frontend components/sync-status.js) shows when
        // Google Calendar last landed; GET …/gcal-status re-reads it.
        return jsonOk({{"queued", queued}, {"synced_at", gcalSyncedAt()}});
    });
    router.get(prefix + "/calendar/gcal-status", [this](const Request& req) {
        if (resolveOptionalPersonId(req) <= 0) return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
        return jsonOk({{"synced_at", gcalSyncedAt()}});
    });
    router.post(prefix + "/calendar/rsvp", [this](const Request& req) {
        return this->handlePostRsvp(req);
    });
    // The live roll call card (mig 544): who the signed-in viewer may
    // answer for on each game of the card — themself and their children.
    router.get(prefix + "/calendar/roll-call/me", [this](const Request& req) {
        return this->handleGetRollCallMe(req);
    });
    router.del(prefix + "/calendar/rsvp", [this](const Request& req) {
        return this->handleDeleteRsvp(req);
    });
    router.get(prefix + "/calendar/drive-times", [this](const Request& req) {
        return this->handleGetDriveTimes(req);
    });
    router.get(prefix + "/calendar/field-clashes", [this](const Request& req) {
        return this->handleGetFieldClashes(req);
    });
    router.get(prefix + "/calendar/schedule-mismatches", [this](const Request& req) {
        return this->handleGetScheduleMismatches(req);
    });
    router.get(prefix + "/calendar/events/:fhEventId", [this](const Request& req) {
        return handleGetEvent(req);
    });
    router.get(prefix + "/calendar/events/:fhEventId/attendance", [this](const Request& req) {
        return this->handleGetEventAttendance(req);
    });
    router.post(prefix + "/calendar/events/:fhEventId/attendance", [this](const Request& req) {
        return this->handlePostEventAttendance(req);
    });
    router.del(prefix + "/calendar/events/:fhEventId/attendance", [this](const Request& req) {
        return this->handleDeleteEventAttendance(req);
    });
    // Cone setups (mig 559): the field layout a practice uses.
    router.get(prefix + "/calendar/events/:fhEventId/cone-setup", [this](const Request& req) {
        return handleGetEventConeSetup(req);
    });
    router.post(prefix + "/calendar/events/:fhEventId/cone-setup", [this](const Request& req) {
        return handlePostEventConeSetup(req);
    });
    router.get(prefix + "/calendar/events/:fhEventId/sides", [this](const Request& req) {
        return handleGetEventSides(req);
    });
    router.post(prefix + "/calendar/events/:fhEventId/sides", [this](const Request& req) {
        return handlePostEventSide(req);
    });
    router.get(prefix + "/calendar/events/:fhEventId/invites", [this](const Request& req) {
        return this->handleGetEventInvites(req);
    });
    router.get(prefix + "/calendar/events/:fhEventId/registration-gaps", [this](const Request& req) {
        return this->handleGetRegistrationGaps(req);
    });
    router.post(prefix + "/calendar/events/:fhEventId/registration-gaps/text", [this](const Request& req) {
        return this->handlePostRegistrationGapText(req);
    });
    router.post(prefix + "/calendar/sms-opt-in-ask", [this](const Request& req) {
        return this->handlePostSmsOptInAsk(req);
    });
    router.post(prefix + "/calendar/events/:fhEventId/invites", [this](const Request& req) {
        return this->handlePostEventInvite(req);
    });
    router.del(prefix + "/calendar/events/:fhEventId/invites/:personId", [this](const Request& req) {
        return this->handleDeleteEventInvite(req);
    });
    router.post(prefix + "/calendar/events/:fhEventId/auto-invites", [this](const Request& req) {
        return this->handlePostAutoInvite(req);
    });
}

// POST /api/calendar/events/:fhEventId/auto-invites — the 🎟 panel's ⭐
// Auto toggle (team_auto_invites, mig 617): {person_id, team_id,
// from_team_id, active}.  true = standing call-down: upsert + back-fill
// this team's upcoming games (skipping any game whose mig-616 cap is
// already full); false = deactivate + revoke the open 'auto' invites on
// future games (hand-sent invites stay).  Coach of the event or admin.
Response CalendarController::handlePostAutoInvite(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    json body;
    try { body = request.getBody().empty() ? json::object() : json::parse(request.getBody()); }
    catch (const std::exception& e) { return jsonError(HttpStatus::BAD_REQUEST, std::string("Invalid JSON: ") + e.what()); }
    const long long teamId   = body.value("team_id", 0LL);
    const long long personId = body.value("person_id", 0LL);
    const long long fromTeam = body.value("from_team_id", 0LL);
    const bool active        = body.value("active", true);
    if (teamId <= 0 || personId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "team_id and person_id required");
    auto* db = Database::getInstance();
    try {
        if (!EventAccess::canCoach(db, gate.personId, fhEventId))
            return jsonError(HttpStatus::FORBIDDEN, "Only coaches and admins can set standing call-downs");
        if (db->query("SELECT 1 FROM fh_event_teams WHERE fh_event_id = $1::bigint AND team_id = $2::int",
                      {std::to_string(fhEventId), std::to_string(teamId)}).empty())
            return jsonError(HttpStatus::BAD_REQUEST, "That team is not on this game");
        const std::string t = std::to_string(teamId), p = std::to_string(personId), f = std::to_string(fromTeam);
        if (active) {
            // No cap here (owner 2026-10-20: invites and Going answers are
            // unlimited) — the team_invite_caps rule binds the lineup only.
            // 👁 Sees yes on this team = standing call-down (mig 1450): the
            // fh_event_invites view gives him every game from now on — no
            // per-game rows to backfill. An open "no" is closed first; an
            // open "yes" stays as it is.
            const std::string uid = resolveUserId(db, gate.personId);
            db->query("UPDATE person_team_sees SET ended_at = now(), ended_by_user_id = NULLIF($3, '')::int "
                      " WHERE team_id = $1::int AND person_id = $2::int AND ended_at IS NULL AND NOT sees", {t, p, uid});
            db->query("INSERT INTO person_team_sees (person_id, team_id, sees, from_team_id, created_by_user_id) "
                      "SELECT $2::int, $1::int, true, NULLIF($3, '0')::int, NULLIF($4, '')::int "
                      " WHERE NOT EXISTS (SELECT 1 FROM person_team_sees WHERE team_id = $1::int AND person_id = $2::int "
                      "                     AND sees AND ended_at IS NULL)", {t, p, f, uid});
        } else {
            const std::string uid = resolveUserId(db, gate.personId);
            db->query("UPDATE person_team_sees SET ended_at = now(), ended_by_user_id = NULLIF($3, '')::int "
                      " WHERE team_id = $1::int AND person_id = $2::int AND sees AND ended_at IS NULL", {t, p, uid});
        }
        return jsonOk({{"active", active}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handlePostAutoInvite: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleGetUpcoming(const Request& request) {
    return upcomingResponse(request, 0);
}

// GET /calendar/events/:fhEventId — one event, in exactly the shape the
// upcoming feed gives it (same query, same visibility rule), whatever its
// date.  Lets a screen open an event from a link instead of needing the
// feed object handed to it.  Members only: 404 covers both "no such event"
// and "not yours to see".
Response CalendarController::handleGetEvent(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    }
    return upcomingResponse(request, fhEventId);
}

// onlyFhEventId > 0 swaps the date window for that one event and answers
// { event } (404 when the caller can't see it); 0 is the feed.
Response CalendarController::upcomingResponse(const Request& request, long long onlyFhEventId) {
    // Parse ?days= with defensible bounds.  A stray days=1000 would drag
    // the response into "next year's practices" territory and blow past
    // the LIMIT — cap at 90 days which covers the longest reasonable
    // planning horizon (a full academic quarter).
    int days = 14;
    if (request.hasQueryParam("days")) {
        try {
            days = std::stoi(request.getQueryParam("days"));
        } catch (...) {
            return jsonError(HttpStatus::BAD_REQUEST,
                             "days must be an integer");
        }
        if (days < 1)  days = 1;
        if (days > 90) days = 90;
    }

    const bool includeUnclassified =
        request.getQueryParam("include_unclassified") == "1" ||
        request.getQueryParam("include_unclassified") == "true";
    const std::string startParam = urlDecode(request.getQueryParam("start"));
    // ?lite=1 — every field but the per-event player lists (rsvps, inactive
    // come back empty): the Calendar's month grid, ~4× faster on a month.
    const bool lite = request.getQueryParam("lite") == "1";

    // Optional session — enriches each event with the caller's RSVP.
    // Anonymous callers see `my_rsvp: null` on every event; no auth
    // error is raised here (write endpoint enforces auth).
    long long personId = resolveOptionalPersonId(request);

    // Club/super admins see everyone's phone and email on the RSVP lists
    // (for the bulk text/email buttons on #my); nobody else does.
    // …and not while viewing as someone else (?asPersonId): view-as shows
    // exactly what that person gets, contact details included.
    const bool viewerIsAdmin = requireAdminLevel(request, {"club", "super"})
                            && request.getQueryParam("asPersonId").empty();

    // Admin view-as: `?asPersonId=N` swaps the effective person for
    // read purposes so an admin sees exactly what N sees.  Ignored
    // for anonymous callers (personId == 0).
    if (personId > 0) {
        if (auto err = applyImpersonation(request, personId, &personId)) {
            return *err;
        }
    }

    try {
        auto* db = Database::getInstance();

        // The query starts from the Google mirror row (gcal_events),
        // joins calendar metadata, and LEFT JOINs FH classification.
        // Default callers still see classified FH events only.  Admin
        // Soccer Calendar can pass include_unclassified=1 to also show
        // raw soccer-calendar Google rows while ops catches up on DSL
        // tagging/classification.  Filters:
        //   * deleted_at IS NULL     — respects the tombstone contract
        //   * status <> 'cancelled'  — belt-and-suspenders; the sync
        //                              worker sets deleted_at when
        //                              status flips to 'cancelled' but
        //                              guarding both makes the query
        //                              correct regardless of order.
        //   * start omitted: starts_at >= now() - 1h and < now()+?days.
        //   * start present: starts_at >= start and < start+?days so
        //                    the admin calendar can page backward and
        //                    forward like Google Calendar.
        //
        // rsvps_open_now is computed here so the frontend doesn't
        // have to re-implement §6.5.2's window check just to decide
        // whether to show the RSVP button vs a countdown.
        //
        // my_rsvp is a LEFT JOIN against fh_event_rsvps for the
        // caller's person_id — NULL when unauthenticated (personId=0)
        // because no persons row has id=0, so the JOIN drops out.
        //
        // teams[] is aggregated in a correlated subquery over the
        // §6.1.5 junction (fh_event_teams) — one row per (event,
        // team) link, JSON-encoded on the DB side so we don't have
        // to reshape it in C++.  Empty array when no teams attached
        // (legacy-classified events without DSL tags).
        //
        // my_rsvp_eligible walks the same junction to team_persons:
        // the caller is eligible when they hold an active membership
        // on ANY team attached to the event (group model — see
        // docs/adr/2026-07-30-roster-membership-rsvp-normalization.md),
        // (a ⛔ suspended man still sees his games, mig 1077).  NULL when anonymous.
        //
        // hangout_link is the Meet URL extracted from the raw gcal
        // event payload — Google puts it on `hangoutLink` for events
        // with a Meet attached.  NULL when no Meet.
        const std::string sql = R"SQL(
            WITH base AS (
            SELECT
                fe.id                  AS fh_event_id,
                fh_event_job_setting(fe.id) AS setting,
                ge.id                  AS gcal_event_id,
                gc.role                AS calendar_role,
                gc.time_zone           AS calendar_time_zone,
                ge.google_event_id,
                ge.recurring_event_id,
                ge.summary,
                ge.description,
                ge.location,
                to_char(ge.starts_at AT TIME ZONE 'UTC',
                        'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS starts_at,
                to_char(ge.ends_at   AT TIME ZONE 'UTC',
                        'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS ends_at,
                ge.all_day,
                ge.status,
                ge.html_link,
                ge.raw->>'hangoutLink' AS hangout_link,
                COALESCE(fe.kind, 'other') AS kind,
                fe.category,
                fe.is_home,
                -- A game on a field WE prep (facilities.field_prep, mig 780):
                -- the setup to lay out — the biggest tagged team's
                -- field_formats.home_setup (U8/U10 7v7 → "7v7"; 9v9 and
                -- 11v11 → "11v11").  NULL anywhere else, home or away.
                (SELECT ff.home_setup
                   FROM facilities f
                   JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
                   JOIN teams t ON t.id = fet.team_id
                   JOIN field_formats ff ON ff.players_per_side = t.field_size
                  WHERE fe.kind = 'match' AND f.id = fe.facility_id AND f.field_prep
                  ORDER BY t.field_size DESC LIMIT 1) AS home_setup,
                fe.match_id,
                fe.opponent,
                -- Opponent crest: gcal_opponent_aliases (migration 258)
                -- first — the hand-seeded, unambiguous mapping from
                -- free-form Opponent: text to a real team, same pattern
                -- as gcal_team_aliases for our own Team:/Club: tags — then
                -- falls back to an exact (case/whitespace-insensitive)
                -- teams.name match for opponents that happen to be typed
                -- verbatim. No fuzzy/substring matching: "Oaklyn United"
                -- as typed is a substring/word-match against three
                -- different scraped team rows, so guessing would risk
                -- showing the wrong club's crest. Third: opponent_logo_cache
                -- (migration 289) — a live TheSportsDb lookup the C++ layer
                -- below performs and caches the first time it sees a new
                -- opponent text; NULLIF collapses its '' ("looked, found
                -- nothing") sentinel back to real NULL. Still-NULL falls
                -- through to the Lighthouse crest on the frontend.
                COALESCE(
                    -- club_aliases + clubs (migration 428): the curated
                    -- opponent-text -> club mapping the #logos page
                    -- maintains, and a club typed by its exact name.
                    (SELECT NULLIF(c.logo_url, '')
                       FROM club_aliases ca
                       JOIN clubs c ON c.id = ca.club_id
                      WHERE fe.opponent IS NOT NULL
                        AND LOWER(BTRIM(ca.alias)) = LOWER(BTRIM(fe.opponent))
                      LIMIT 1),
                    (SELECT NULLIF(c.logo_url, '') FROM clubs c
                      WHERE fe.opponent IS NOT NULL
                        AND LOWER(BTRIM(c.name)) = LOWER(BTRIM(fe.opponent))
                        AND c.logo_id IS NOT NULL
                      LIMIT 1),
                    (SELECT t.logo_url
                       FROM gcal_opponent_aliases goa
                       JOIN teams t ON t.id = goa.team_id
                      WHERE fe.opponent IS NOT NULL
                        AND LOWER(BTRIM(goa.alias)) = LOWER(BTRIM(fe.opponent))
                      LIMIT 1),
                    (SELECT t.logo_url FROM teams t
                      WHERE fe.opponent IS NOT NULL
                        AND LOWER(BTRIM(t.name)) = LOWER(BTRIM(fe.opponent))
                      LIMIT 1),
                    (SELECT NULLIF(olc.logo_url, '') FROM opponent_logo_cache olc
                      WHERE fe.opponent IS NOT NULL
                        AND LOWER(BTRIM(olc.opponent_text)) = LOWER(BTRIM(fe.opponent))
                      LIMIT 1)
                ) AS opponent_logo_url,
                -- Have we ever attempted a live lookup for this opponent
                -- text, success or not? Gates the C++ fallback below so we
                -- hit the external API once per distinct opponent, not on
                -- every request.
                (EXISTS (
                    SELECT 1 FROM opponent_logo_cache olc
                     WHERE fe.opponent IS NOT NULL
                       AND LOWER(BTRIM(olc.opponent_text)) = LOWER(BTRIM(fe.opponent))
                ) OR EXISTS (
                    SELECT 1 FROM club_aliases ca
                     WHERE fe.opponent IS NOT NULL
                       AND LOWER(BTRIM(ca.alias)) = LOWER(BTRIM(fe.opponent))
                )) AS opponent_logo_checked,
                fe.fh_notes,
                -- Tag, else the league default the classifier filled in
                -- (migration 395) — so the card never needs the raw tags.
                to_char(fe.arrival_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS arrival_label,
                to_char(fe.arrival_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS arrival_at_iso,
                to_char(fe.warmup_at  AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS warmup_label,
                to_char(fe.kickoff_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS kickoff_label,
                fe.league,
                -- The league's own crest, whenever the gcal `League:` tag
                -- is set (owner, 2026-08-28: "we should always have league
                -- logo if league var is set"). Same
                -- fh_events.league -> gcal_league_aliases -> organizations
                -- chain EventController's LEAGUE_CREST_SQL uses, but keyed
                -- straight off fh_events rather than through matches, so a
                -- practice or pickup carrying a League: tag gets one too.
                --
                -- This is what tells two intra-squad games apart on the
                -- RSVP card: "Lighthouse APSL vs Lighthouse Liga 1" has
                -- Lighthouse on both sides, so opponent_logo_url resolves
                -- to the same crest for both and a player cannot see which
                -- game is which.
                -- From fh_event_leagues (migration 318), not by splitting
                -- fh_events.league here: one event can belong to two
                -- leagues (intra-squad APSL vs Liga 1, cross-league
                -- friendlies, cup ties), and that is a many-to-many
                -- relationship rather than a string to be parsed at each
                -- call site. Comma-separated on the way out only because
                -- the JSON field is one string; the frontend splits it to
                -- render one badge per league.
                (SELECT string_agg(DISTINCT o.logo_url, ',')
                   FROM fh_event_leagues fel
                   JOIN organizations o ON o.id = fel.organization_id
                  WHERE fel.fh_event_id = fe.id) AS league_logo_url,
                -- Derived from the release rule (migration 335): opening a
                -- week early opens its practice RSVPs too.
                CASE
                    WHEN fh_event_rsvps_open_at(fe.id) IS NULL THEN NULL
                    ELSE to_char(fh_event_rsvps_open_at(fe.id) AT TIME ZONE 'UTC',
                                 'YYYY-MM-DD"T"HH24:MI:SS"Z"')
                END AS rsvps_open_at,
                (fh_event_rsvps_open_at(fe.id) IS NULL
                 OR fh_event_rsvps_open_at(fe.id) <= now()) AS rsvps_open_now,
                mr.response    AS my_rsvp,
                mr.created_via AS my_rsvp_created_via,
                -- Late / leaving early (migration 436): NULL = on time.
                to_char(mr.arrive_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS my_arrive_at,
                to_char(mr.leave_at  AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS my_leave_at,
                to_char(mr.arrive_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS my_arrive_label,
                to_char(mr.leave_at  AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS my_leave_label,
                -- The viewer's event job(s) (mig 625 #jobs, player
                -- visibility): their own assignment and their kids' on
                -- this event, title + description straight from
                -- job_definitions.  A toggled-off job (event_job_offs —
                -- tents) is skipped even if a stale assignment row
                -- survives until the next auto-assign pass.  Empty array
                -- when nothing is assigned yet — assignment happens on
                -- #jobs open and on every RSVP write, never here (this
                -- is the hot read path).
                (
                    SELECT COALESCE(jsonb_agg(jsonb_build_object(
                               'title',       d.title,
                               'description', d.description,
                               'person_id',   ja.person_id,
                               'first_name',  COALESCE(jp.first_name, ''),
                               'is_self',     ja.person_id = $1::int,
                               'not_done',    ja.not_done)
                           ORDER BY d.sort_order, d.id), '[]'::jsonb)::text
                      FROM job_assignments ja
                      JOIN job_definitions d ON d.id = ja.job_definition_id
                      JOIN persons jp ON jp.id = ja.person_id
                     WHERE ja.fh_event_id = fe.id
                       AND (ja.person_id = $1::int OR fh_is_guardian($1::int, jp.id))
                       AND ja.job_definition_id IN (SELECT fh_event_job_def_ids(fe.id))
                       AND NOT EXISTS (
                             SELECT 1 FROM event_job_offs o
                              WHERE o.fh_event_id = ja.fh_event_id
                                AND o.job_definition_id = ja.job_definition_id)
                ) AS my_jobs_json,
                (
                    SELECT COUNT(*)::int
                    FROM fh_event_teams fet2
                    WHERE fet2.fh_event_id = fe.id
                ) AS team_count,
                (
                    EXISTS (
                        SELECT 1
                        FROM admins a
                        JOIN users u ON u.id = a.user_id
                        WHERE u.person_id = $1::int
                    )
                    OR EXISTS (
                        SELECT 1
                        FROM fh_event_teams fet
                        WHERE fet.fh_event_id = fe.id
                          AND (
                              EXISTS (
                                  SELECT 1
                                  FROM team_persons tp
                                  WHERE tp.team_id = fet.team_id
                                    AND tp.person_id = $1::int
                                    AND tp.removed_at IS NULL
                                    -- Call-up-gated team (mig 605): roster
                                    -- membership grants players nothing; an
                                    -- invite (below) is the only way in.
                                    AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                              )
                              OR EXISTS (
                                  SELECT 1
                                  FROM team_coaches tc
                                  JOIN coaches co ON co.id = tc.coach_id
                                  WHERE tc.team_id = fet.team_id
                                    AND tc.ended_at IS NULL
                                    AND co.person_id = $1::int
                                    AND NOT fh_coach_off_schedule(co.person_id, tc.team_id, fe.id)   -- mig 955
                              )
                          )
                    )
                    -- Club pass call-ups (migration 329) deliberately do NOT
                    -- grant visibility here (owner, 2026-09-12): a parent
                    -- seeing the older team's game on their kid's page
                    -- could not tell it from the kid's own game. An
                    -- explicit invite (fh_event_invites, migration 355)
                    -- is the only way in for a call-up or play-down.
                    OR fh_event_invited(fe.id, $1::int)
                    OR fh_event_covering(fe.id, $1::int)   -- 🔁 mig 1640: covering it
                    OR fh_event_cover_asked(fe.id, $1::int)   -- 🆘 mig 1640: asked to cover it (the text's link opens it)
                    OR fh_event_volunteering(fe.id, $1::int)   -- 🙋 mig 5395: their volunteer job (Physio / Streaming)
                ) AS eligible,
                -- `eligible` without the admin pass: the caller is on this
                -- event themselves (rostered player, its coach, or invited).
                -- #my shows only these (+ guardian events) so an admin's My
                -- page is their own week, not the whole club's (owner
                -- 2026-09-17: "my page for coaches and admin should be for
                -- them and not an admin type view").
                (
                    EXISTS (
                        SELECT 1
                        FROM fh_event_teams fet
                        WHERE fet.fh_event_id = fe.id
                          AND (
                              EXISTS (
                                  SELECT 1
                                  FROM team_persons tp
                                  WHERE tp.team_id = fet.team_id
                                    AND tp.person_id = $1::int
                                    AND tp.removed_at IS NULL
                                    -- Call-up-gated team (mig 605): see
                                    -- `eligible` above — invite-only.
                                    AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                              )
                              OR EXISTS (
                                  SELECT 1
                                  FROM team_coaches tc
                                  JOIN coaches co ON co.id = tc.coach_id
                                  WHERE tc.team_id = fet.team_id
                                    AND tc.ended_at IS NULL
                                    AND co.person_id = $1::int
                                    AND NOT fh_coach_off_schedule(co.person_id, tc.team_id, fe.id)   -- mig 955
                              )
                          )
                    )
                    OR fh_event_invited(fe.id, $1::int)
                    OR fh_event_covering(fe.id, $1::int)   -- 🔁 mig 1640: covering it
                    OR fh_event_cover_asked(fe.id, $1::int)   -- 🆘 mig 1640: asked to cover it — on their calendar with the badge
                    -- Club staff (migration 430, owner 2026-09-25): full-
                    -- time staff see every team's events on their own
                    -- page without a coach row per team.  Admin level is
                    -- still deliberately NOT a pass here.
                    OR fh_event_staff(fe.id, $1::int)
                    -- 🙋 A volunteer's job (mig 5395, owner 12/05 "sagustume and
                    -- corredor are vol physios so they should see apsl home games
                    -- as a 'job' like coaches").
                    OR fh_event_volunteering(fe.id, $1::int)
                ) AS is_mine,
                -- Which hat the viewer wears on THIS event (migration 438,
                -- owner 2026-09-25: dual-role people need "COACH" /
                -- "PLAYER" on each card; staff see "STAFF" on teams they
                -- neither coach nor play for).  Coaching a tagged team
                -- beats playing on one; an invite beats staff.  NULL for a
                -- guardian-only card — the child's row says who.
                CASE
                    WHEN EXISTS (
                        SELECT 1 FROM fh_event_teams fet
                        JOIN team_coaches tc ON tc.team_id = fet.team_id AND tc.ended_at IS NULL
                        JOIN coaches co ON co.id = tc.coach_id
                        WHERE fet.fh_event_id = fe.id AND co.person_id = $1::int
                          AND NOT fh_coach_off_schedule(co.person_id, tc.team_id, fe.id)
                    ) THEN 'coach'
                    WHEN fh_event_covering(fe.id, $1::int) THEN 'coach'   -- 🔁 mig 1640
                    WHEN EXISTS (
                        SELECT 1 FROM fh_event_teams fet
                        JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL
                                            AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                        WHERE fet.fh_event_id = fe.id AND tp.person_id = $1::int
                    ) THEN 'player'
                    WHEN fh_event_invited(fe.id, $1::int) THEN 'invited'
                    WHEN fh_event_volunteering(fe.id, $1::int) THEN 'volunteer'   -- 🙋 mig 5395
                    WHEN fh_event_staff(fe.id, $1::int) THEN 'staff'
                END AS my_role,
                -- 🙋 Their volunteer job(s) on THIS event ("🩺 Physio"), mig 5395.
                (SELECT v.jobs FROM fh_event_volunteer_people(fe.id) v WHERE v.person_id = $1::int) AS my_job,
                -- How much the viewer gets on THIS event (mig 1362, Event
                -- Center slice 1): player | coach | admin.  A permission, not
                -- the hat label above — the frontend picks its Viewer class.
                fh_event_viewer_tier(fe.id, $1::int) AS viewer_tier,
                -- 🎟 Asked in from another squad (mig 1069): which way and
                -- from where ({dir: up|down|null, from}), so #my can say
                -- CALL-UP · APSL and why the game is on their week.
                CASE WHEN fh_event_invited(fe.id, $1::int)
                     THEN fh_event_invite_badge(fe.id, $1::int)::text END AS my_callup,
                -- 🪑 mig 1607: the viewer is a Reserve for this event, not
                -- asked yet — may answer, owes nothing (the band skips it).
                ($1::int > 0 AND fh_event_reserve_waiting(fe.id, $1::int)) AS my_reserve_waiting,
                -- ⛔ Suspended for this game (mig 1077): the card shows it
                -- with no Go / No.  'league' | 'club' | NULL.
                fh_event_suspension(fe.id, $1::int) AS my_suspension,
                fh_event_suspension_until(fe.id, $1::int) AS my_suspension_until,
                -- Coach who also plays on this event's team (mig 688): the
                -- card offers Both / Playing / Coaching only when Going.
                fh_event_dual_role(fe.id, $1::int) AS dual_role,
                (SELECT r.role_choice FROM fh_event_rsvps r
                  WHERE r.fh_event_id = fe.id AND r.person_id = $1::int) AS my_role_choice,
                -- Guardian visibility (2026-08-28).  A parent of a
                -- rostered child holds no team_persons row of their own,
                -- so `eligible` is false for them and every one of their
                -- kid's practices was filtered out of their calendar.
                --
                -- Deliberately a SEPARATE column rather than another OR
                -- inside `eligible`: that flag also gates the caller's
                -- OWN Go/No row, which is keyed on the caller's
                -- person_id in fh_event_rsvps. A guardian's RSVP for
                -- their kid is submitted as a distinct call naming the
                -- child (see `guardian_targets` below and
                -- CalendarController::resolveRsvpTarget), which writes
                -- the row under the CHILD's person_id — never the
                -- parent's — so the parent never shows up on the
                -- who's-going list as a player themselves.
                -- Which of the caller's children are on this event's
                -- roster.  NULL (string_agg over no rows) means none,
                -- which is exactly the is_guardian test — so this one
                -- subquery answers both questions and the outer SELECT
                -- derives the boolean from it.  Naming the children is
                -- not decoration: a parent with two players cannot
                -- otherwise tell whose practice a card refers to.
                (
                    SELECT string_agg(DISTINCT kids.n, ', ') FROM (
                        -- Start from the caller's OWN children (person_guardians,
                        -- mig 682) and only then look at the roster: the old
                        -- order ran fh_roster_row_grants on every player of
                        -- every event before asking "is this my kid?" —
                        -- ~1 ms an event for the 99% who are no one's parent
                        -- (11/18 calendar speed).  Same rows out.
                        SELECT child.first_name || ' ' || child.last_name AS n
                        FROM person_guardians pg
                        JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
                        JOIN team_persons tp ON tp.team_id = fet.team_id
                                            AND tp.person_id = pg.child_person_id
                                            AND tp.removed_at IS NULL
                        JOIN persons child ON child.id = tp.person_id
                        WHERE pg.guardian_person_id = $1::int
                          AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                        UNION
                        -- Invited kids (fh_event_invites, migration 355):
                        -- a call-up the coach explicitly invited. Age-
                        -- eligibility alone stopped counting 2026-09-12.
                        SELECT child.first_name || ' ' || child.last_name
                        FROM fh_event_invites i
                        JOIN persons child ON child.id = i.person_id
                        WHERE i.fh_event_id = fe.id AND i.revoked_at IS NULL
                          AND fh_is_guardian($1::int, child.id)
                    ) kids
                ) AS guardian_children,
                -- Just the invited subset, for the "why can I see this" line.
                (
                    SELECT string_agg(DISTINCT child.first_name || ' ' || child.last_name, ', ')
                    FROM fh_event_invites i
                    JOIN persons child ON child.id = i.person_id
                    WHERE i.fh_event_id = fe.id AND i.revoked_at IS NULL
                      AND fh_is_guardian($1::int, child.id)
                ) AS invited_children,
                -- Structured sibling of guardian_children above, used to
                -- actually drive the guardian's Go/No buttons (one row
                -- per child). Excludes a suspended child the same way
                -- `eligible` excludes a suspended caller — otherwise the
                -- button would render enabled and then 403 on submit.
                COALESCE((
                    SELECT jsonb_agg(x ORDER BY x->>'name')
                    FROM (
                        SELECT DISTINCT jsonb_build_object(
                                   'person_id', child.id,
                                   'name', child.first_name || ' ' || child.last_name,
                                   'callup', false,
                                   -- ⛔ mig 1077: sees the game, no Go/No
                                   'suspension', fh_event_suspension(fe.id, child.id),
                                   'suspension_until', fh_event_suspension_until(fe.id, child.id)
                               ) AS x
                        -- Caller's own children first (see guardian_children).
                        FROM person_guardians pg
                        JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
                        JOIN team_persons tp ON tp.team_id = fet.team_id
                                            AND tp.person_id = pg.child_person_id
                                            AND tp.removed_at IS NULL
                        JOIN persons child ON child.id = tp.person_id
                        WHERE pg.guardian_person_id = $1::int
                          AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                        UNION
                        -- Invited kids (migration 355). Flagged so the card
                        -- says "invited to play up" instead of treating it
                        -- as the kid's own game.
                        SELECT jsonb_build_object(
                                   'person_id',   child.id,
                                   'name',        child.first_name || ' ' || child.last_name,
                                   'callup',      true,
                                   'callup_from', ft.name,
                                   'callup_badge', fh_event_invite_badge(fe.id, child.id)   -- mig 1069
                               )
                        FROM fh_event_invites i
                        JOIN persons child ON child.id = i.person_id
                        LEFT JOIN teams ft ON ft.id = i.from_team_id
                        WHERE i.fh_event_id = fe.id AND i.revoked_at IS NULL
                          AND fh_is_guardian($1::int, child.id)
                    ) sub
                ), '[]'::jsonb) AS guardian_targets,
                -- Pickup side / practice group (match_lineups.squad_color,
                -- set on #event-center) for the caller and their children
                -- — "which team am I on?".  Colour label + hex from
                -- squad_colors (migration 372).
                COALESCE((
                    SELECT jsonb_agg(jsonb_build_object(
                               'person_id', sp.id, 'code', sc.code,
                               'label', sc.label, 'hex', sc.hex))
                    FROM match_lineups ml
                    JOIN players spl     ON spl.id = ml.player_id
                    JOIN persons sp      ON sp.id = spl.person_id
                    JOIN squad_colors sc ON sc.code = ml.squad_color
                    WHERE ml.fh_event_id = fe.id
                      AND (sp.id = $1::int OR fh_is_guardian($1::int, sp.id))
                ), '[]'::jsonb) AS my_sides,
                COALESCE((
                    SELECT jsonb_agg(
                        jsonb_build_object(
                            'id',              t.id,
                            'name',            t.name,
                            'label',           t.label,
                            'short_label',     t.short_label,
                            -- The team's own colour — Event Center's tile badge (mig 778).
                            'color',           t.color,
                            'field_size',      t.field_size,   -- practice card pitch (11/13)
                            'gender_category', t.gender_category,
                            'logo_url',        t.logo_url,
                            -- The team's section ("Mens", "Boys" …) and whether it is the
                            -- caller's own (on its roster, coaching it, or a child on it) —
                            -- a title names only the caller's sections (owner 11/18 "it
                            -- should not say Men, Boys & Girls for Naranjo … same for everyone").
                            'section',         (SELECT cs.name FROM club_sections cs WHERE cs.id = t.club_section_id),
                            -- 📣 Roll call on the event's 📇 CONTACT (owner 11/30 "what
                            -- happended to the role caall into gm featuer. should be in
                            -- contact for the event right?"): the section's policy
                            -- (club_sections.rsvp_roll_call, mig 543) and whether it has
                            -- a GroupMe to post to (rsvp_roll_call_chat_slug — Men).
                            'roll_call',       COALESCE((SELECT cs.rsvp_roll_call FROM club_sections cs WHERE cs.id = t.club_section_id), false),
                            'roll_call_groupme', EXISTS (SELECT 1 FROM club_sections cs
                                                   JOIN chats c ON c.slug = cs.rsvp_roll_call_chat_slug
                                                   JOIN chat_integrations ci ON ci.chat_id = c.id AND ci.post_messages
                                                   JOIN chat_providers p ON p.id = ci.provider_id AND p.name = 'groupme' AND p.is_active
                                                  WHERE cs.id = t.club_section_id),
                            'is_mine',         ($1::int > 0 AND (
                                                  EXISTS (SELECT 1 FROM team_persons tp
                                                           WHERE tp.team_id = t.id AND tp.removed_at IS NULL
                                                             AND (tp.person_id = $1::int
                                                                  OR tp.person_id IN (SELECT g.child_person_id FROM person_guardians g
                                                                                       WHERE g.guardian_person_id = $1::int)))
                                                  OR EXISTS (SELECT 1 FROM team_coaches tc JOIN coaches co ON co.id = tc.coach_id
                                                              WHERE tc.team_id = t.id AND tc.ended_at IS NULL AND co.person_id = $1::int))),
                            -- The RSVP group the team trains in
                            -- (rsvp_team_groups, mig 419: 4:30 kids /
                            -- 5:30 kids / Men) — #my's whose-schedule
                            -- pills group practices by it (mig 525).
                            'rsvp_group',      (SELECT g.label FROM rsvp_team_group_teams gt
                                                  JOIN rsvp_team_groups g ON g.id = gt.group_id AND g.is_active
                                                 WHERE gt.team_id = t.id ORDER BY g.sort_order, g.id LIMIT 1),
                            -- The squad this fixture is actually FOR.
                            -- Every mens game is tagged with both APSL
                            -- and Liga 1 (the other squad is RSVP-
                            -- eligible), so the tag list alone cannot
                            -- say which league game it is. A team is
                            -- primary when its own league's organization
                            -- is one of the event's leagues
                            -- (fh_event_leagues, migration 318):
                            -- teams -> divisions -> seasons -> leagues
                            -- -> organizations. Youth games are tagged
                            -- with exactly one team, which is primary
                            -- the same way (PPR). Practices carry no
                            -- league row, so nothing is primary there
                            -- and the card shows every tagged team.
                            'is_primary',      EXISTS (
                                SELECT 1
                                  FROM divisions     d
                                  JOIN seasons       s   ON s.id  = d.season_id
                                  JOIN leagues       l   ON l.id  = s.league_id
                                  JOIN fh_event_leagues fel
                                       ON fel.organization_id = l.organization_id
                                      AND fel.fh_event_id     = fe.id
                                 WHERE d.id = t.division_id
                            )
                        )
                        ORDER BY t.id
                    )
                    FROM fh_event_teams fet
                    JOIN teams t ON t.id = fet.team_id
                    WHERE fet.fh_event_id = fe.id
                ), '[]'::jsonb) AS teams_json,
                -- ?lite=1 (the 📅 Calendar's month grid, 11/16): no player lists —
                -- they are most of the cost and a month cell never shows them.
                CASE WHEN $6::bool THEN '[]'::jsonb ELSE COALESCE((
                    SELECT jsonb_agg(
                        jsonb_build_object(
                                                        'person_id',      roster.person_id,
                                                        'first_name',     roster.first_name,
                                                        'last_name',      roster.last_name,
                                                        'name',           roster.name,
                                                        'response',       roster.response,
                                                        'created_via',    roster.created_via,
                                                        -- Late / leaving early (migration 436): NULL = on time.
                                                        'arrive_at',      to_char(roster.arrive_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"'),
                                                        'leave_at',       to_char(roster.leave_at  AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"'),
                                                        'arrive_label',   to_char(roster.arrive_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM'),
                                                        'leave_label',    to_char(roster.leave_at  AT TIME ZONE 'America/New_York', 'FMHH12:MI AM'),
                                                        'single_age',     roster.single_age,
                                                        'team_ids',       to_jsonb(roster.team_ids),
                                                        -- 🪑 of those, the teams he is only a Reserve / Inactive on —
                                                        -- the practice card files him under a team he is a Regular on
                                                        -- (owner 11/20, Asif: Regular L1 + Reserve APSL → "put him under liga 1")
                                                        'reserve_team_ids', (SELECT COALESCE(jsonb_agg(tp.team_id), '[]'::jsonb)
                                                                               FROM team_persons tp
                                                                               JOIN squad_statuses ss ON ss.id = tp.squad_status_id AND ss.code IN ('inactive', 'standby')
                                                                              WHERE tp.person_id = roster.person_id AND tp.removed_at IS NULL
                                                                                AND tp.team_id = ANY(roster.team_ids)),
                                                        'responded_at',   roster.responded_at,
                                                        'is_pickup_only', roster.is_pickup_only,
                                                        'is_coach',       roster.is_coach,
                                                        'is_callup',      roster.is_callup,
                                                        'callup_from',    roster.callup_from,
                                                        -- ⭐ CALL-UP / CALL-DOWN chip (mig 1024)
                                                        'callup_badge',   CASE WHEN roster.is_callup
                                                                               THEN fh_event_invite_badge(fe.id, roster.person_id) END,
                                                        'phone',          roster.phone,
                                                        'email',          roster.email,
                                                        -- Youth: the guardian who signs in and RSVPs
                                                        -- (persons.parent_person_id). NULL for adults.
                                                        -- #my per-row reminders mint the magic link
                                                        -- for this id when present (auth model 2026-09-05).
                                                        'parent_person_id', roster.parent_person_id,
                                                        -- Under the dues line (migration 416)?  A yes from
                                                        -- someone over it is kept but counted apart
                                                        -- (owner 2026-09-23: "keep but don't count in
                                                        -- totals instead use sep total for ineligible").
                                                        -- Admins only ($7; owner 2026-11-18: "nobody except
                                                        -- admin should be seeing financial info about anyone
                                                        -- but themselves") — NULL for everyone else, which the
                                                        -- screens read as eligible.
                                                        'dues_eligible', CASE WHEN $7::bool THEN fh_dues_eligible(roster.person_id) END,
                                                        -- 🩹 Open injury (mig 510; owner 2026-10-20: "it just
                                                        -- marks them injured for game but they can see it but
                                                        -- unless they change it it auto marks them injured") —
                                                        -- an injured player with NO explicit answer reads as
                                                        -- Injured, not No response; an answer always wins.
                                                        'injury', fh_person_injury_label(roster.person_id),
                                                        -- ⛔ mig 1077: own section, out of No response
                                                        'suspension', fh_event_suspension(fe.id, roster.person_id),
                                                        -- 👋 mig 1520: never answered anything → Not chasing fold
                                                        'needs_onboard', fh_person_needs_onboard(roster.person_id),
                                                        -- Practice card pitch (owner 11/13 "i like it on pitch"):
                                                        -- the spot (1–11) he has started at most in games.
                                                        'usual_position', (SELECT ml.position_id FROM match_lineups ml JOIN players pl ON pl.id = ml.player_id
                                                                            WHERE pl.person_id = roster.person_id AND ml.zone = 'starter' AND ml.position_id BETWEEN 1 AND 11
                                                                            GROUP BY ml.position_id ORDER BY count(*) DESC, ml.position_id LIMIT 1),
                                                        -- 👪 A kid's parents, by name (mig 5418; owner 12/06 "for coach
                                                        -- view … so i see who is whose parents").  Coaches and admins
                                                        -- of the event only — stripped below for everyone else.
                                                        'parents', (SELECT string_agg(NULLIF(trim(concat_ws(' ', gp.first_name, gp.last_name)), ''), ', ' ORDER BY pg.is_primary DESC, gp.id)
                                                                      FROM person_guardians pg JOIN persons gp ON gp.id = pg.guardian_person_id
                                                                     WHERE pg.child_person_id = roster.person_id)
                        )
                                                ORDER BY CASE roster.response
                                   WHEN 'yes' THEN 1
                                                                     WHEN 'no' THEN 2
                                                                     WHEN 'maybe' THEN 3
                                   ELSE 4
                                 END,
                                                                 roster.last_name ASC,
                                                                 roster.first_name ASC,
                                                                 roster.person_id ASC
                    )
                                        FROM (
                                                -- Players (team_persons) unioned with coaches (team_coaches, §5.3
                                                -- roster-membership-adjacent but a separate role/table entirely) —
                                                -- coaches are RSVP-eligible (see EXISTS block below / EventAccess)
                                                -- but were invisible in this player-facing "who's going" list since it
                                                -- only ever walked team_persons. DISTINCT ON (person_id) picks the
                                                -- player row over the coach row on the rare overlap (ORDER BY is_coach
                                                -- puts is_coach=false first).
                                                SELECT DISTINCT ON (combined.person_id)
                                                             combined.person_id,
                                                             combined.first_name,
                                                             combined.last_name,
                                                             combined.name,
                                                             combined.response,
                                                             combined.created_via,
                                                             combined.arrive_at,
                                                             combined.leave_at,
                                                             combined.single_age,
                                                             combined.team_ids,
                                                             combined.responded_at,
                                                             combined.is_pickup_only,
                                                             combined.is_coach,
                                                             combined.is_callup,
                                                             combined.callup_from,
                                                             combined.phone,
                                                             combined.email,
                                                             combined.parent_person_id
                                                    FROM (
                                                        SELECT
                                                             p.id AS person_id,
                                                             p.first_name,
                                                             p.last_name,
                                                             NULLIF(TRIM(CONCAT_WS(' ', p.first_name, p.last_name)), '') AS name,
                                                             er.response,
                                                             er.created_via,
                                                             er.arrive_at,
                                                             er.leave_at,
                                                             -- Grouping on #my (migration 446): single age for
                                                             -- youth bands, tagged teams the person is on for men.
                                                             fh_youth_single_age(p.birth_date, fh_season_end_year(ge.starts_at)) AS single_age,
                                                             (SELECT array_agg(fet2.team_id ORDER BY fet2.team_id)
                                                                FROM fh_event_teams fet2
                                                                JOIN team_persons tp2 ON tp2.team_id = fet2.team_id AND tp2.removed_at IS NULL
                                                               WHERE fet2.fh_event_id = fe.id AND tp2.person_id = p.id) AS team_ids,
                                                             CASE
                                                                     WHEN er.responded_at IS NULL THEN NULL
                                                                     ELSE to_char(er.responded_at AT TIME ZONE 'UTC',
                                                                                                'YYYY-MM-DD"T"HH24:MI:SS"Z"')
                                                             END AS responded_at,
                                                             CASE
                                                                     -- "Pickup only" means this person's ONLY
                                                                     -- connection to THIS event's tagged teams is via
                                                                     -- the generic Pickup(909) pool —
                                                                     -- not via any specifically-named team tagged on
                                                                     -- the event (any live mens squad). Computed
                                                                     -- person-level (scoped to fe.id's own tagged
                                                                     -- teams) rather than per-row, so it's stable
                                                                     -- under DISTINCT ON regardless of which of a
                                                                     -- multi-team person's rows wins the tie. The
                                                                     -- test is NOT IN (909) rather than a
                                                                     -- whitelist of squad ids: an earlier hardcoded
                                                                     -- whitelist predated the trialist teams and
                                                                     -- wrongly hid trialists tagged on their own
                                                                     -- practice events. Naming the two pool teams
                                                                     -- instead means a new squad needs no edit here.
                                                                     -- Practice (908) dropped from the test with
                                                                     -- migration 309: a practice is a calendar
                                                                     -- event with teams tagged on it, so there is
                                                                     -- no practice pool to exclude any more.
                                                                     WHEN fe.category = 'mens' THEN NOT EXISTS (
                                                                             SELECT 1
                                                                                 FROM team_persons tp_sel
                                                                                 JOIN fh_event_teams fet_sel
                                                                                   ON fet_sel.team_id = tp_sel.team_id
                                                                                WHERE tp_sel.person_id    = p.id
                                                                                    AND tp_sel.removed_at IS NULL
                                                                                    AND fet_sel.fh_event_id = fe.id
                                                                                    AND tp_sel.team_id <> 909
                                                                     )
                                                                     ELSE false
                                                             END AS is_pickup_only,
                                                             false AS is_coach,
                                                             false AS is_callup,
                                                             NULL::text AS callup_from,
                                                             -- Youth players usually have no contact rows of their
                                                             -- own (signup collected the parent's) — fall back to
                                                             -- the guardian's phone/email so reminders reach
                                                             -- someone, same pattern as PersonPayments.cpp/LeadsController.cpp.
                                                             COALESCE(
                                                               (SELECT phone_number FROM person_phones
                                                                 WHERE person_id = p.id AND can_receive_sms = true
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1),
                                                               (SELECT phone_number FROM person_phones
                                                                 WHERE person_id = p.parent_person_id AND can_receive_sms = true
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1)
                                                             ) AS phone,
                                                             COALESCE(
                                                               (SELECT email FROM person_emails
                                                                 WHERE person_id = p.id
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1),
                                                               (SELECT email FROM person_emails
                                                                 WHERE person_id = p.parent_person_id
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1)
                                                             ) AS email,
                                                             p.parent_person_id
                                                        FROM fh_event_teams fet
                                                        JOIN team_persons tp
                                                            ON tp.team_id = fet.team_id
                                                           AND tp.removed_at IS NULL
                                                           -- Call-up-gated team (mig 605): the
                                                           -- who's-going list shows invitees
                                                           -- (their own UNION branch), never
                                                           -- the whole gated roster.
                                                           AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                                                        JOIN persons p ON p.id = tp.person_id
                                                        LEFT JOIN fh_event_rsvps er
                                                            ON er.fh_event_id = fe.id
                                                         AND er.person_id   = p.id
                                                     WHERE fet.fh_event_id = fe.id
                                                       -- 💤 Inactive on this team (mig 945,
                                                       -- owes_practice_rsvps = false): not asked,
                                                       -- so never in No response — listed only
                                                       -- once he answers (owner 2026-11-03).
                                                       AND (er.response IS NOT NULL
                                                            -- 🎟 called up / reminded for THIS event (mig 1607):
                                                            -- on the list → No response until he answers.
                                                            OR fh_event_asked(fe.id, p.id)
                                                            OR NOT EXISTS (SELECT 1 FROM squad_statuses ss
                                                                            WHERE ss.id = tp.squad_status_id
                                                                              AND NOT fh_squad_owes_practice(ss.id, tp.team_id)))

                                                        UNION ALL

                                                        SELECT
                                                             p.id,
                                                             p.first_name,
                                                             p.last_name,
                                                             NULLIF(TRIM(CONCAT_WS(' ', p.first_name, p.last_name)), ''),
                                                             er.response,
                                                             er.created_via,
                                                             er.arrive_at,
                                                             er.leave_at,
                                                             -- Grouping on #my (migration 446): single age for
                                                             -- youth bands, tagged teams the person is on for men.
                                                             fh_youth_single_age(p.birth_date, fh_season_end_year(ge.starts_at)) AS single_age,
                                                             (SELECT array_agg(fet2.team_id ORDER BY fet2.team_id)
                                                                FROM fh_event_teams fet2
                                                                JOIN team_persons tp2 ON tp2.team_id = fet2.team_id AND tp2.removed_at IS NULL
                                                               WHERE fet2.fh_event_id = fe.id AND tp2.person_id = p.id) AS team_ids,
                                                             CASE
                                                                     WHEN er.responded_at IS NULL THEN NULL
                                                                     ELSE to_char(er.responded_at AT TIME ZONE 'UTC',
                                                                                                'YYYY-MM-DD"T"HH24:MI:SS"Z"')
                                                             END,
                                                             false,
                                                             true,
                                                             false,
                                                             NULL::text,
                                                             (SELECT phone_number FROM person_phones
                                                               WHERE person_id = p.id AND can_receive_sms = true
                                                               ORDER BY is_primary DESC, id ASC LIMIT 1),
                                                             (SELECT email FROM person_emails
                                                               WHERE person_id = p.id
                                                               ORDER BY is_primary DESC, id ASC LIMIT 1),
                                                             p.parent_person_id
                                                        FROM (
                                                            SELECT co.person_id
                                                              FROM fh_event_teams fet
                                                              JOIN team_coaches tc
                                                                  ON tc.team_id = fet.team_id
                                                                 AND tc.ended_at IS NULL
                                                              JOIN coaches co ON co.id = tc.coach_id
                                                             WHERE fet.fh_event_id = fe.id
                                                               AND NOT fh_coach_off_schedule(co.person_id, tc.team_id, fe.id)   -- mig 955
                                                            UNION ALL
                                                            -- 🔁 covering it / 🟢 its slot is their session (migs 1640, 1643)
                                                            SELECT xc.person_id
                                                              FROM fh_event_extra_coaches(fe.id) xc
                                                             WHERE NOT EXISTS (SELECT 1 FROM fh_event_teams fet3
                                                                                 JOIN team_coaches tc3 ON tc3.team_id = fet3.team_id AND tc3.ended_at IS NULL
                                                                                WHERE fet3.fh_event_id = fe.id AND tc3.coach_id = xc.coach_id)
                                                            UNION
                                                            -- 🙋 volunteers working it (Physio / Streaming, mig 5395) — staff, never player totals
                                                            SELECT vp.person_id FROM fh_event_volunteer_people(fe.id) vp
                                                        ) ec
                                                        JOIN persons p ON p.id = ec.person_id
                                                        LEFT JOIN fh_event_rsvps er
                                                            ON er.fh_event_id = fe.id
                                                         AND er.person_id   = p.id

                                                        UNION ALL

                                                        -- Invited players (fh_event_invites,
                                                        -- migration 355): a youth call-up or a
                                                        -- men's play-down the coach explicitly
                                                        -- invited. Age-eligible call-ups alone
                                                        -- were dropped from this list 2026-09-12.
                                                        -- A 'yes' here means AVAILABLE, not
                                                        -- selected — the frontend words it so.
                                                        SELECT
                                                             p.id,
                                                             p.first_name,
                                                             p.last_name,
                                                             NULLIF(TRIM(CONCAT_WS(' ', p.first_name, p.last_name)), ''),
                                                             er.response,
                                                             er.created_via,
                                                             er.arrive_at,
                                                             er.leave_at,
                                                             -- Grouping on #my (migration 446): single age for
                                                             -- youth bands, tagged teams the person is on for men.
                                                             fh_youth_single_age(p.birth_date, fh_season_end_year(ge.starts_at)) AS single_age,
                                                             (SELECT array_agg(fet2.team_id ORDER BY fet2.team_id)
                                                                FROM fh_event_teams fet2
                                                                JOIN team_persons tp2 ON tp2.team_id = fet2.team_id AND tp2.removed_at IS NULL
                                                               WHERE fet2.fh_event_id = fe.id AND tp2.person_id = p.id) AS team_ids,
                                                             CASE
                                                                     WHEN er.responded_at IS NULL THEN NULL
                                                                     ELSE to_char(er.responded_at AT TIME ZONE 'UTC',
                                                                                                'YYYY-MM-DD"T"HH24:MI:SS"Z"')
                                                             END,
                                                             false,
                                                             false,
                                                             true,
                                                             ft.name::text,
                                                             COALESCE(
                                                               (SELECT phone_number FROM person_phones
                                                                 WHERE person_id = p.id AND can_receive_sms = true
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1),
                                                               (SELECT phone_number FROM person_phones
                                                                 WHERE person_id = p.parent_person_id AND can_receive_sms = true
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1)
                                                             ),
                                                             COALESCE(
                                                               (SELECT email FROM person_emails
                                                                 WHERE person_id = p.id
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1),
                                                               (SELECT email FROM person_emails
                                                                 WHERE person_id = p.parent_person_id
                                                                 ORDER BY is_primary DESC, id ASC LIMIT 1)
                                                             ),
                                                             p.parent_person_id
                                                        FROM fh_event_invites i
                                                        JOIN persons p ON p.id = i.person_id
                                                        LEFT JOIN teams ft ON ft.id = i.from_team_id
                                                        LEFT JOIN fh_event_rsvps er
                                                            ON er.fh_event_id = fe.id
                                                         AND er.person_id   = p.id
                                                       WHERE i.fh_event_id = fe.id
                                                         AND i.revoked_at IS NULL
                                                         -- 🪑 Seeing the game is not being asked (mig 1607): an
                                                         -- invitee is on the list once called up / reminded for
                                                         -- this event, or once he answers — till then the
                                                         -- Reserves fold (inactive_json) holds him.
                                                         AND (er.response IS NOT NULL OR fh_event_asked(fe.id, p.id))
                                                    ) combined
                                                 -- Coaching only (mig 688) keeps the coach row; otherwise the player row.
                                                 ORDER BY combined.person_id,
                                                          (combined.is_coach = EXISTS (SELECT 1 FROM fh_event_rsvps rc
                                                              WHERE rc.fh_event_id = fe.id AND rc.person_id = combined.person_id
                                                                AND rc.role_choice = 'coach')) DESC,
                                                          combined.is_coach ASC,
                                                          -- A man with his own spot on the event's team AND an
                                                          -- open invite is the team's, never a ⭐ call-up
                                                          -- (owner 2026-11-04; was an arbitrary pick).
                                                          combined.is_callup ASC
                                        ) roster
                                        WHERE roster.is_pickup_only = false
                                             OR roster.response = 'yes'
                ), '[]'::jsonb) END AS rsvps_json,
                -- 💤 Inactive (mig 945 squad status; owner 2026-11-03: "show in
                -- sep section on all screens including event center so i
                -- don't bother with them").  Everyone 💤 on every team this
                -- event is tagged with (no live non-inactive spot there, no
                -- invite), who hasn't said yes — a yes brings him back
                -- (fh_inactive_back_on_yes).  Kept out of rsvps_json so no
                -- count or reminder ever sees them; screens list them in
                -- their own fold and drop them from their other groups.
                -- ?lite=1 (the 📅 Calendar's month grid, 11/16): no player lists —
                -- they are most of the cost and a month cell never shows them.
                CASE WHEN $6::bool THEN '[]'::jsonb ELSE COALESCE((
                    SELECT jsonb_agg(jsonb_build_object(
                               'person_id',  p.id,
                               'first_name', p.first_name,
                               'last_name',  p.last_name,
                               'name',       NULLIF(TRIM(CONCAT_WS(' ', p.first_name, p.last_name)), ''),
                               'response',   er.response,
                               'parent_person_id', p.parent_person_id,
                               -- 📞 men's Standby (mig 1530) rides here too, with
                               -- contacts for 📣 Ask Standby (admins only — the
                               -- C++ below strips them for everyone else)
                               'standby',    EXISTS (SELECT 1 FROM fh_event_teams fet
                                                       JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL
                                                       JOIN squad_statuses ss ON ss.id = tp.squad_status_id AND ss.code = 'standby'
                                                      WHERE fet.fh_event_id = fe.id AND tp.person_id = p.id)
                                             -- seeing the game without a Regular spot = a Reserve too (mig 1607)
                                             OR fh_event_invited(fe.id, p.id),
                               -- the team he would come up from (league list / invite), for the card
                               'callup_from', (SELECT ft.name FROM fh_event_invites i JOIN teams ft ON ft.id = i.from_team_id
                                                WHERE i.fh_event_id = fe.id AND i.person_id = p.id AND i.revoked_at IS NULL
                                                ORDER BY i.created_at LIMIT 1),
                               'phone',      fh_recipient_phone(p.id, p.id),
                               'email',      fh_recipient_email(p.id, p.id))
                           ORDER BY p.last_name, p.first_name, p.id)
                      FROM persons p
                      LEFT JOIN fh_event_rsvps er ON er.fh_event_id = fe.id AND er.person_id = p.id
                     -- 🪑 mig 1607: Reserve/Inactive rows on the event's teams AND
                     -- everyone who only sees it (invites), until asked for it.
                     WHERE p.id IN (SELECT tp.person_id
                                      FROM fh_event_teams fet
                                      JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL
                                      JOIN squad_statuses ss ON ss.id = tp.squad_status_id AND ss.code IN ('inactive', 'standby')
                                     WHERE fet.fh_event_id = fe.id
                                    UNION
                                    SELECT i.person_id FROM fh_event_invites i
                                     WHERE i.fh_event_id = fe.id AND i.revoked_at IS NULL)
                       AND fh_event_reserve_waiting(fe.id, p.id)
                       AND er.response IS DISTINCT FROM 'yes'
                ), '[]'::jsonb) END AS inactive_json,
                CASE
                    WHEN $1::int = 0 OR fe.id IS NULL THEN NULL
                    ELSE (
                        EXISTS (
                            SELECT 1
                            FROM admins a
                            JOIN users u ON u.id = a.user_id
                            WHERE u.person_id = $1::int
                        )
                        OR EXISTS (
                            SELECT 1
                            FROM fh_event_teams fet
                            WHERE fet.fh_event_id = fe.id
                              AND (
                                  EXISTS (
                                      SELECT 1
                                      FROM team_persons tp
                                      WHERE tp.team_id = fet.team_id
                                        AND tp.person_id = $1::int
                                        AND tp.removed_at IS NULL
                                        AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id)
                                  )
                                  OR EXISTS (
                                      SELECT 1
                                      FROM team_coaches tc
                                      JOIN coaches co ON co.id = tc.coach_id
                                      WHERE tc.team_id = fet.team_id
                                        AND tc.ended_at IS NULL
                                        AND co.person_id = $1::int
                                        AND NOT fh_coach_off_schedule(co.person_id, tc.team_id, fe.id)   -- mig 955
                                  )
                              )
                        )
                        OR fh_event_invited(fe.id, $1::int)
                        OR fh_event_covering(fe.id, $1::int)   -- 🔁 mig 1640
                        OR fh_event_volunteering(fe.id, $1::int)   -- 🙋 mig 5395
                    )
                END AS my_rsvp_eligible,
                -- 💸 The fine for leaving THIS event unanswered (owner 11/18
                -- "make it really clear they have not set availability …
                -- show fine as label"): fh_person_fines_all's rules (mig
                -- 460/1403) for this one person — their own roster row on
                -- the event's team, not call-up-only, not a paper spot,
                -- not exempt / injured / dues-blocked; the rate in force
                -- that day.  NULL = no fine (youth, women, coaches, parents).
                CASE
                    WHEN $1::int = 0 OR fe.id IS NULL
                      OR fe.kind NOT IN ('practice', 'match', 'intrasquad') THEN NULL
                    -- 🪑 mig 1607: a Reserve not yet called up owes no answer, so no fine.
                    WHEN fh_event_reserve_waiting(fe.id, $1::int) THEN NULL
                    ELSE (
                        SELECT MAX(fh_fine_amount_usd(t.club_id, t.club_section_id,
                                   CASE WHEN fe.kind = 'practice' THEN 'missed_rsvp_practice' ELSE 'missed_rsvp_game' END,
                                   (ge.starts_at AT TIME ZONE 'America/New_York')::date))
                          FROM fh_event_teams fet
                          JOIN team_persons tp ON tp.team_id = fet.team_id
                                              AND tp.person_id = $1::int
                                              AND tp.removed_at IS NULL
                                              AND NOT tp.invite_only
                          JOIN teams t ON t.id = fet.team_id AND t.is_active AND t.club_section_id IS NOT NULL
                         WHERE fet.fh_event_id = fe.id
                           AND ge.starts_at >= tp.joined_at
                           AND NOT fh_team_callup_only(tp.team_id)
                           AND NOT fh_fine_exempt($1::int)
                           AND NOT fh_person_injured_at($1::int, ge.starts_at)
                           AND fh_dues_eligible_at($1::int, t.club_id, ge.starts_at)
                    )
                END AS my_rsvp_fine_usd,
                -- Schedule release window (migration 334) as it applies
                -- to THIS event (mig 627): the week's end, stretched to
                -- cover an early-opened weekday match ("show the weekday
                -- game but not the other stuff until sunday 8pm").
                -- My Schedule hides events past it. NULL when untagged.
                (
                    SELECT to_char(fh_event_window_end(t.club_id, t.club_section_id, ge.starts_at, fe.kind) AT TIME ZONE 'UTC',
                                   'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"')
                    FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id
                    WHERE fet.fh_event_id = fe.id
                    ORDER BY fet.team_id LIMIT 1
                ) AS schedule_window_end,
                ge.starts_at            AS raw_starts_at,
                ge.id                   AS raw_gcal_id
                        FROM gcal_events ge
            JOIN gcal_calendars gc ON gc.id = ge.calendar_id
                        LEFT JOIN fh_events fe ON fe.gcal_event_id = ge.id
            LEFT JOIN fh_event_rsvps mr
                   ON mr.fh_event_id = fe.id
                  AND mr.person_id   = $1::int
            WHERE ge.deleted_at IS NULL
                            AND COALESCE(ge.status, '') <> 'cancelled'
              AND ($5::bigint = 0 OR fe.id = $5::bigint)
              AND ge.starts_at >= CASE
                  WHEN $5::bigint > 0 THEN '-infinity'::timestamptz
                  WHEN $4 = '' THEN ((now() AT TIME ZONE 'America/New_York')::date) AT TIME ZONE 'America/New_York'
                  -- The start DATE is a club-local day, never a bare
                  -- ::timestamptz (session is UTC, so 'YYYY-MM-DD' cast
                  -- that way means the previous day 8 PM Eastern — a
                  -- Sunday-night game rode into the new week's feed all
                  -- week; owner 10/21: "don't show any sunday games
                  -- previous even if they kickoff after 8pm").
                  ELSE ($4::date::timestamp) AT TIME ZONE 'America/New_York'
                END
              AND ge.starts_at < CASE
                  WHEN $5::bigint > 0 THEN 'infinity'::timestamptz
                  WHEN $4 = '' THEN now() + ($2::int * INTERVAL '1 day')
                  ELSE (($4::date::timestamp) AT TIME ZONE 'America/New_York') + ($2::int * INTERVAL '1 day')
                END
                               AND (
                                        fe.id IS NOT NULL
                                   OR ($3::bool AND (gc.role = 'soccer' OR ge.summary ILIKE '%Soccer%'))
                               )
            )
            -- Team-scoped visibility: everyone (player, coach, or admin)
            -- only sees events for teams they're actually on/coach —
            -- `eligible` already ORs in "caller is admin" so admins keep
            -- seeing every event for free. Anonymous callers ($1=0) are
            -- left unfiltered (unchanged public-calendar behavior).
            SELECT base.*, (base.guardian_children IS NOT NULL) AS is_guardian,
                   -- When this viewer, as a coach, is due at a practice:
                   -- the start less the longest lead of the event's
                   -- training groups (rsvp_team_groups
                   -- .coach_arrival_minutes_before, mig 529).  NULL for
                   -- players, parents, games and groups with no lead.
                   (SELECT (ge2.starts_at - make_interval(mins => lead.mins))
                      FROM fh_events fe2
                      JOIN gcal_events ge2 ON ge2.id = fe2.gcal_event_id
                     CROSS JOIN LATERAL (
                           SELECT MAX(g.coach_arrival_minutes_before) AS mins
                             FROM fh_event_teams fet
                             JOIN rsvp_team_group_teams gt ON gt.team_id = fet.team_id
                             JOIN rsvp_team_groups g ON g.id = gt.group_id AND g.is_active
                            WHERE fet.fh_event_id = fe2.id) lead
                     WHERE fe2.id = base.fh_event_id
                       AND base.my_role IN ('coach', 'staff')
                       AND base.kind = 'practice'
                       AND lead.mins IS NOT NULL) AS coach_arrival_at,
                   -- 🆘 an open coach cover ask on it (mig 1640): the card's
                   -- badge for coach/admin viewers, ✋ on the event page.
                   (base.viewer_tier IN ('coach', 'admin') OR fh_event_cover_asked(base.fh_event_id, $1::int))
                     AND EXISTS (SELECT 1 FROM coach_covers cc
                                  WHERE cc.fh_event_id = base.fh_event_id AND cc.status = 'open') AS cover_open
            FROM base
            WHERE $1::int = 0 OR base.eligible
               OR base.guardian_children IS NOT NULL
            ORDER BY base.raw_starts_at ASC, base.raw_gcal_id ASC
            LIMIT 500
        )SQL";

        pqxx::result rows = db->query(sql, {
            std::to_string(personId),
            std::to_string(days),
                        includeUnclassified ? "true" : "false",
            startParam,
            std::to_string(onlyFhEventId),
            lite ? "true" : "false",
            viewerIsAdmin ? "true" : "false",
        });

        // Whole alias table, once per request — it is a handful of rows
        // and the audit needs it for every event's (club, team) pairs.
        std::set<std::string> aliasKeys;
        try {
            auto ar = db->query("SELECT club_alias, team_alias FROM gcal_team_aliases");
            for (const auto& r : ar) {
                aliasKeys.insert(std::string(r["club_alias"].c_str()) + "|"
                               + std::string(r["team_alias"].c_str()));
            }
        } catch (const std::exception& e) {
            // Audit is advisory; a failure here must not cost the caller
            // their calendar.  Empty set == every pair reads as unknown,
            // so bail to "no audit" instead by leaving it empty and
            // skipping the pair check below.
            std::cerr << "[CalendarController] tag audit alias load failed: "
                      << e.what() << std::endl;
        }
        const bool auditPairs = !aliasKeys.empty();

        json events = json::array();
        events.get_ref<json::array_t&>().reserve(rows.size());
        std::vector<std::string> logosToFind;   // new opponents → background lookup (below)

        for (const auto& row : rows) {
            json ev;
            ev["fh_event_id"]       = longLongOrNull(row, "fh_event_id");
            ev["gcal_event_id"]     = row["gcal_event_id"].as<long long>();
            ev["calendar_role"]     = row["calendar_role"].c_str();
            ev["calendar_time_zone"]= row["calendar_time_zone"].c_str();
            ev["google_event_id"]   = row["google_event_id"].c_str();
            ev["recurring_event_id"]= textOrNull(row, "recurring_event_id");
            ev["summary"]           = textOrNull(row, "summary");
            ev["description"]       = textOrNull(row, "description");
            ev["location"]          = textOrNull(row, "location");
            ev["starts_at"]         = row["starts_at"].c_str();
            ev["ends_at"]           = row["ends_at"].c_str();
            ev["all_day"]           = row["all_day"].as<bool>();
            ev["status"]            = row["status"].c_str();
            ev["html_link"]         = textOrNull(row, "html_link");
            ev["hangout_link"]      = textOrNull(row, "hangout_link");
            ev["kind"]              = row["kind"].c_str();
            ev["category"]          = textOrNull(row, "category");
            ev["is_home"]           = boolOrNull(row, "is_home");
            ev["home_setup"]        = textOrNull(row, "home_setup");
            ev["match_id"]          = longLongOrNull(row, "match_id");
            ev["opponent"]          = textOrNull(row, "opponent");
            ev["opponent_logo_url"] = textOrNull(row, "opponent_logo_url");
            ev["league"]            = textOrNull(row, "league");
            ev["arrival_label"]     = textOrNull(row, "arrival_label");
            ev["arrival_at"]        = textOrNull(row, "arrival_at_iso");
            ev["warmup_label"]      = textOrNull(row, "warmup_label");
            ev["kickoff_label"]     = textOrNull(row, "kickoff_label");
            // Coach's own arrival for a practice (mig 529), ISO + NY label.
            if (row["coach_arrival_at"].is_null()) { ev["coach_arrival_at"] = nullptr; ev["coach_arrival_label"] = nullptr; }
            else {
                auto ca = Database::getInstance()->query(
                    "SELECT to_char($1::timestamptz AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS iso, "
                    "       to_char($1::timestamptz AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS label",
                    {row["coach_arrival_at"].c_str()});
                ev["coach_arrival_at"]    = ca[0]["iso"].c_str();
                ev["coach_arrival_label"] = ca[0]["label"].c_str();
            }
            ev["league_logo_url"]   = textOrNull(row, "league_logo_url");
            // No DB match (hand-seeded alias / exact teams.name / prior
            // cache) — look it up once per distinct opponent text and cache
            // whatever we found (or didn't).  Since 12/01 in the background
            // (owner "pages should load w/o … then assemble in later"): the
            // card shows no crest now, the page redraws when one lands.
            if (ev["opponent_logo_url"].is_null()
                && !row["opponent"].is_null()
                && std::string(row["kind"].c_str()) == "match"
                && !row["opponent_logo_checked"].as<bool>()) {
                const std::string opp = row["opponent"].as<std::string>();
                if (std::find(logosToFind.begin(), logosToFind.end(), opp) == logosToFind.end()) logosToFind.push_back(opp);
            }
            ev["fh_notes"]          = textOrNull(row, "fh_notes");
            // What this event's description is missing, in plain words,
            // naming the variable to add.  Empty array == fully tagged.
            // The admin Soccer Calendar (#calendar) badges any event
            // with a non-empty list; player-facing screens ignore it.
            {
                json issues = json::array();
                if (!row["description"].is_null()) {
                    for (const auto& s : auditTags(row["description"].as<std::string>(),
                                                   aliasKeys, auditPairs,
                                                   row["summary"].is_null() ? std::string() : row["summary"].as<std::string>(),
                                                   row["kind"].is_null() ? std::string() : row["kind"].as<std::string>())) {
                        issues.push_back(s);
                    }
                }
                ev["tag_issues"] = std::move(issues);
            }
            ev["rsvps_open_at"]     = textOrNull(row, "rsvps_open_at");
            // indoor / outdoor (mig 931 fh_event_job_setting: the facility's
            // indoor_jobs_from) — the practice card draws that pitch (owner 11/13).
            ev["setting"]           = textOrNull(row, "setting");
            ev["rsvps_open_now"]    = row["rsvps_open_now"].as<bool>();
            ev["my_rsvp"]           = textOrNull(row, "my_rsvp");
            ev["my_rsvp_created_via"]= textOrNull(row, "my_rsvp_created_via");
            ev["my_arrive_at"]      = textOrNull(row, "my_arrive_at");
            ev["my_leave_at"]       = textOrNull(row, "my_leave_at");
            ev["my_arrive_label"]   = textOrNull(row, "my_arrive_label");
            ev["my_leave_label"]    = textOrNull(row, "my_leave_label");
            ev["my_rsvp_eligible"]  = boolOrNull(row, "my_rsvp_eligible");
            ev["my_reserve_waiting"] = boolOrNull(row, "my_reserve_waiting");
            if (row["my_rsvp_fine_usd"].is_null()) ev["my_rsvp_fine_usd"] = nullptr;
            else ev["my_rsvp_fine_usd"] = row["my_rsvp_fine_usd"].as<double>();
            // The viewer's + their kids' event jobs (mig 625) — [] when
            // none assigned (or anonymous: person 0 matches nobody).
            try {
                ev["my_jobs"] = json::parse(row["my_jobs_json"].c_str());
            } catch (...) {
                ev["my_jobs"] = json::array();
            }
            ev["is_mine"]           = row["is_mine"].as<bool>();
            ev["my_role"]           = textOrNull(row, "my_role");
            ev["my_job"]            = textOrNull(row, "my_job");   // 🙋 mig 5395
            ev["viewer_tier"]       = textOrNull(row, "viewer_tier");
            ev["cover_open"]        = !row["cover_open"].is_null() && row["cover_open"].as<bool>();   // 🆘 mig 1640
            ev["my_suspension"]       = textOrNull(row, "my_suspension");
            ev["my_suspension_until"] = textOrNull(row, "my_suspension_until");
            if (row["my_callup"].is_null()) ev["my_callup"] = nullptr;
            else { try { ev["my_callup"] = json::parse(row["my_callup"].c_str()); } catch (...) { ev["my_callup"] = nullptr; } }
            ev["dual_role"]         = row["dual_role"].as<bool>();
            ev["my_role_choice"]    = textOrNull(row, "my_role_choice");
            ev["is_guardian"]       = row["is_guardian"].as<bool>();
            ev["guardian_children"] = textOrNull(row, "guardian_children");
            ev["schedule_window_end"] = textOrNull(row, "schedule_window_end");
            ev["guardian_targets"]  = json::parse(row["guardian_targets"].c_str());
            ev["my_sides"]          = json::parse(row["my_sides"].c_str());
            {
                const bool eligible = row["eligible"].as<bool>();
                const bool guardian = row["is_guardian"].as<bool>();
                const int teamCount = row["team_count"].as<int>();
                if (row["my_rsvp_eligible"].is_null()) {
                    ev["my_rsvp_eligibility_reason"] = nullptr;
                } else if (!eligible) {
                    if (guardian) {
                        // The caller has no RSVP row of their own here,
                        // but the frontend renders a working Go/No row
                        // per guardian_targets entry right on this card
                        // — this reason string only explains why the
                        // caller's OWN row is absent, not that RSVPing
                        // is impossible.
                        const std::string kids = row["guardian_children"].is_null()
                            ? std::string("your player")
                            : row["guardian_children"].as<std::string>();
                        const bool onlyInvited = !row["invited_children"].is_null()
                            && row["invited_children"].as<std::string>() == kids;
                        ev["my_rsvp_eligibility_reason"] = onlyInvited
                            ? "You can see this because " + kids + " was invited to play in this game."
                            : "You can see this because " + kids + " is on the roster.";
                    } else if (teamCount == 0) {
                        ev["my_rsvp_eligibility_reason"] = "This event has no roster attached yet — ops needs to add Team:/Club: tags to the Google Calendar description.";
                    } else {
                        ev["my_rsvp_eligibility_reason"] = "You are not on the roster for this event.";
                    }
                } else {
                    ev["my_rsvp_eligibility_reason"] = nullptr;
                }
            }
            // teams comes from the DB as a JSONB aggregate string
            // (jsonb_agg → text via row["…"].c_str()).  Parse it back
            // into a json array — cheap because the payload is tiny
            // (0..a few teams per event) and it lets the frontend see
            // a real array instead of an opaque string.
            try {
                ev["teams"] = json::parse(row["teams_json"].c_str());
            } catch (...) {
                ev["teams"] = json::array();
            }
            // The who's-coming list carries names, phones and emails — it is
            // for signed-in members only.  This endpoint also answers with
            // no login (the public schedule pages), and until 2026-09-18 it
            // handed the full list to anyone who asked.
            ev["rsvps"] = json::array();
            if (personId > 0) {
                try {
                    ev["rsvps"] = json::parse(row["rsvps_json"].c_str());
                    // Other people's phone / email ride along for the
                    // bulk Text All / Email Going buttons, which are for
                    // club admins only (owner 2026-09-25: "they should
                    // not have option to email and text everyone").
                    // Everyone else gets names and answers, nothing to dial.
                    if (!viewerIsAdmin && ev["rsvps"].is_array()) {
                        for (auto& r : ev["rsvps"]) { r.erase("phone"); r.erase("email"); }
                    }
                    // 👪 Parents' names are for the event's coaches and admins (mig 5418).
                    {
                        const std::string tier = row["viewer_tier"].is_null() ? "" : row["viewer_tier"].c_str();
                        if (tier != "coach" && tier != "admin" && ev["rsvps"].is_array())
                            for (auto& r : ev["rsvps"]) r.erase("parents");
                    }
                } catch (...) {}
            }
            // 💤 Inactive players on this event's teams (names only) — same
            // signed-in gate as the who's-coming list.
            ev["inactive"] = json::array();
            if (personId > 0) {
                try {
                    ev["inactive"] = json::parse(row["inactive_json"].c_str());
                    if (!viewerIsAdmin && ev["inactive"].is_array())
                        for (auto& r : ev["inactive"]) { r.erase("phone"); r.erase("email"); }
                } catch (...) {}
            }
            events.push_back(std::move(ev));
        }

        // 🚗 Carpool heads-up on each card (mig 1105): one batched read for
        // the events that have a carpool; every other event gets [].
        {
            std::string ids = "{";
            bool first = true;
            for (auto& e : events) {
                e["carpools"] = json::array();
                if (e.contains("fh_event_id") && e["fh_event_id"].is_number_integer()) {
                    ids += (first ? "" : ",") + std::to_string(e["fh_event_id"].get<long long>());
                    first = false;
                }
            }
            ids += "}";
            if (!first) {
                try {
                    std::map<long long, json> byEvent;
                    for (const auto& r : db->query(
                             "SELECT x.fh_event_id, fh_event_carpool_summary(x.fh_event_id, $2::int)::text AS j "
                             "  FROM (SELECT DISTINCT fh_event_id FROM fh_event_departures "
                             "         WHERE cancelled_at IS NULL AND fh_event_id = ANY($1::bigint[])) x",
                             {ids, std::to_string(personId)}))
                        byEvent[r["fh_event_id"].as<long long>()] = json::parse(r["j"].c_str());
                    for (auto& e : events)
                        if (e["fh_event_id"].is_number_integer()) {
                            auto it = byEvent.find(e["fh_event_id"].get<long long>());
                            if (it != byEvent.end()) e["carpools"] = it->second;
                        }
                } catch (const std::exception& ex) {
                    std::cerr << "[calendar feed] carpool summary: " << ex.what() << std::endl;
                }
                // 🖼 Pictures on the card (fh_event_graphics, mig 1584): public
                // club_files only, so a plain <img> loads them.
                try {
                    for (auto& e : events) e["graphics"] = json::array();
                    std::map<long long, json> byEvent;
                    for (const auto& r : db->query(
                             "SELECT g.fh_event_id, f.id, f.original_filename, f.title, g.link_url "
                             "  FROM fh_event_graphics g JOIN club_files f ON f.id = g.club_file_id "
                             " WHERE g.fh_event_id = ANY($1::bigint[]) AND f.visibility = 'public' "
                             " ORDER BY g.sort_order, g.id", {ids})) {
                        auto& arr = byEvent[r["fh_event_id"].as<long long>()];
                        if (!arr.is_array()) arr = json::array();
                        arr.push_back({{"url", "/api/files/dl/" + std::string(r["id"].c_str()) + "/" + r["original_filename"].c_str()},
                                       {"title", r["title"].c_str()},
                                       {"link", r["link_url"].is_null() ? json(nullptr) : json(r["link_url"].c_str())}});
                    }
                    for (auto& e : events)
                        if (e["fh_event_id"].is_number_integer()) {
                            auto it = byEvent.find(e["fh_event_id"].get<long long>());
                            if (it != byEvent.end()) e["graphics"] = it->second;
                        }
                } catch (const std::exception& ex) {
                    std::cerr << "[calendar feed] event graphics: " << ex.what() << std::endl;
                }
            }
        }
        if (!logosToFind.empty()) {
            BackgroundSync::kick("opponent_logos", 0, "", [this, logosToFind](std::string&, bool& changed) {
                for (const auto& opp : logosToFind) if (fetchAndCacheOpponentLogo(opp)) changed = true;
                return true;
            });
        }

        // FH-only season fixtures (team_schedule_fixtures, mig 362) for the
        // view-only "My schedule ahead" list on #schedules.  Members only,
        // scoped like events: own team, a child's team, a coached team, or
        // admin.  A fixture drops out once that team has a calendar game
        // on the same local day — gcal stays the truth for anything with
        // an RSVP, this is just the look-ahead.  #my ignores the field.
        if (onlyFhEventId > 0) {
            if (events.empty()) {
                return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
            }
            return jsonOk(json{{"event", events[0]}});
        }

        json fixtures = json::array();
        if (personId > 0) {
            pqxx::result fx = db->query(R"SQL(
                SELECT f.id, f.team_id, t.name AS team_name, t.label AS team_label,
                       to_char(f.starts_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS starts_at,
                       to_char(f.ends_at   AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS ends_at,
                       f.opponent, f.is_home, f.location
                  FROM team_schedule_fixtures f
                  JOIN teams t ON t.id = f.team_id
                 WHERE COALESCE(f.ends_at, f.starts_at) > now()
                   AND f.starts_at < now() + ($2::int * INTERVAL '1 day')
                   AND (
                        EXISTS (SELECT 1 FROM admins a JOIN users u ON u.id = a.user_id
                                 WHERE u.person_id = $1::int)
                     OR EXISTS (SELECT 1 FROM team_persons tp
                                  LEFT JOIN persons child ON child.id = tp.person_id
                                 WHERE tp.team_id = f.team_id AND tp.removed_at IS NULL
                                   AND NOT fh_team_callup_only(tp.team_id) AND NOT tp.invite_only
                                   AND (tp.person_id = $1::int OR fh_is_guardian($1::int, child.id)))
                     OR EXISTS (SELECT 1 FROM team_coaches tc JOIN coaches co ON co.id = tc.coach_id
                                 WHERE tc.team_id = f.team_id AND tc.ended_at IS NULL
                                   AND co.person_id = $1::int)
                   )
                   AND NOT EXISTS (
                        SELECT 1 FROM fh_events fe
                          JOIN gcal_events ge ON ge.id = fe.gcal_event_id
                          JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
                         WHERE fet.team_id = f.team_id
                           AND fe.kind = 'match'
                           AND ge.deleted_at IS NULL
                           AND COALESCE(ge.status, '') <> 'cancelled'
                           AND (ge.starts_at AT TIME ZONE 'America/New_York')::date
                             = (f.starts_at  AT TIME ZONE 'America/New_York')::date
                   )
                 ORDER BY f.starts_at
            )SQL", { std::to_string(personId), std::to_string(days) });
            for (const auto& r : fx) {
                json f = {
                    {"id",        r["id"].as<int>()},
                    {"starts_at", r["starts_at"].c_str()},
                    {"ends_at",   r["ends_at"].is_null() ? json(nullptr) : json(r["ends_at"].c_str())},
                    {"opponent",  r["opponent"].c_str()},
                    {"is_home",   r["is_home"].is_null() ? json(nullptr) : json(r["is_home"].as<bool>())},
                    {"location",  r["location"].is_null() ? json(nullptr) : json(r["location"].c_str())},
                    {"team", {
                        {"id",    r["team_id"].as<int>()},
                        {"name",  r["team_name"].c_str()},
                        {"label", r["team_label"].is_null() ? json(nullptr) : json(r["team_label"].c_str())},
                    }},
                };
                fixtures.push_back(std::move(f));
            }
        }

        // Dues eligibility (migration 416) for the caller and each child
        // on their page, keyed by person id: #my says who is not eligible
        // for games and practices, the balance, the least payment that
        // gets them back under the line, and where to pay.
        json dues = json::object();
        try {
            // Same standing the Event Center notices strip reads (NoticeBoard).
            for (const auto& d : DuesStanding::forPersonAndKids(db, personId))
                dues[std::to_string(d.personId)] = d.toJson();
        } catch (const std::exception& e) {
            std::cerr << "[calendar/upcoming] dues lookup failed: " << e.what() << std::endl;
        }

        json ageBands = json::array();
        for (const auto& b : db->query(
                 "SELECT label, min_age, max_age FROM rsvp_age_bands "
                 " WHERE club_id = $1::int AND is_active ORDER BY sort_order, min_age",
                 {std::to_string(WelcomeLog::kLighthouseClubId)})) {
            ageBands.push_back({{"label", b["label"].c_str()}, {"min_age", b["min_age"].as<int>()},
                                {"max_age", b["max_age"].as<int>()}});
        }
        json viewer = nullptr;
        if (personId > 0) {
            auto vp = db->query("SELECT first_name, last_name FROM persons WHERE id = $1::int", {std::to_string(personId)});
            if (!vp.empty()) {
                viewer = {{"person_id", personId},
                          {"first_name", textOrNull(vp[0], "first_name")},
                          {"last_name",  textOrNull(vp[0], "last_name")}};
            }
        }
        json body = {
            {"days",   days},
            {"count",  events.size()},
            {"events", std::move(events)},
            {"dues",   std::move(dues)},
            // Lets a screen that works signed-out too (#schedules) tell a
            // member's team-scoped list from the anonymous unfiltered one.
            {"signed_in", personId > 0},
            {"fixtures", std::move(fixtures)},
            // Who the page is for (after view-as), so a parent who also
            // plays sees "James (you)" and "Grace" as separate rows.
            {"viewer", viewer},
            // Youth age bands for the who's-going lists (migration 446).
            {"age_bands", std::move(ageBands)},
        };
        if (!startParam.empty()) {
            body["start"] = startParam;
        }
        return jsonOk(body);

    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleGetUpcoming: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

std::optional<std::string> CalendarController::fetchAndCacheOpponentLogo(const std::string& opponentText) {
    if (opponentText.empty()) return std::nullopt;

    // Ops sometimes types the league right into the Opponent: tag itself
    // ("Real Central NJ APSL", "German American Kickers Liga 1") to tell
    // two same-week fixtures apart — real enough club-name text for a
    // person reading the card, but it makes the opponent's actual name
    // unsearchable verbatim. Strip one trailing league/division token
    // before searching; the cache key stays the untouched original text
    // so it still matches this exact Opponent: tag next time.
    static const std::regex trailingLeague(
        R"(\s+(APSL|Liga\s?1|Liga\s?2|Adult|Pickup|Practice)\s*$)",
        std::regex::icase);
    const std::string searchText = std::regex_replace(opponentText, trailingLeague, "");

    std::string logoUrl;  // stays empty on any miss/failure — that's the cache's "checked, nothing found" sentinel
    try {
        HttpClient http;
        // TheSportsDb's public test key ("3") — free tier, no account
        // needed, standard for exactly this "look up a club crest by
        // name" use case. Single best-effort attempt; any failure just
        // falls through to caching an empty result.
        const std::string url = "https://www.thesportsdb.com/api/v1/json/3/searchteams.php?t="
                               + HttpClient::urlEncode(searchText);
        auto res = http.get(url);
        if (res.ok()) {
            auto body = json::parse(res.body, nullptr, false);
            if (!body.is_discarded() && body.contains("teams") && body["teams"].is_array()
                && !body["teams"].empty()) {
                const auto& team = body["teams"][0];
                // v1 searchteams.php calls the crest field strBadge (NOT
                // strTeamBadge, which exists in the schema but is always
                // null here) — strLogo as a fallback for the rare record
                // that has a wordmark logo but no badge.
                if (team.contains("strBadge") && team["strBadge"].is_string()
                    && !team["strBadge"].get<std::string>().empty()) {
                    logoUrl = team["strBadge"].get<std::string>();
                } else if (team.contains("strLogo") && team["strLogo"].is_string()) {
                    logoUrl = team["strLogo"].get<std::string>();
                }
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::fetchAndCacheOpponentLogo(" << opponentText
                  << "): " << e.what() << std::endl;
    }

    try {
        Database::getInstance()->query(
            "INSERT INTO opponent_logo_cache (opponent_text, logo_url, source) "
            "VALUES ($1, $2, 'thesportsdb') "
            "ON CONFLICT (LOWER(BTRIM(opponent_text))) "
            "DO UPDATE SET logo_url = EXCLUDED.logo_url, fetched_at = now()",
            {opponentText, logoUrl});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::fetchAndCacheOpponentLogo: cache write failed: "
                  << e.what() << std::endl;
    }

    // Nothing anywhere for a brand-new opponent: queue the one-time web
    // search (migration 432).  ClubLogoSearchScheduler does the rest and
    // the crest appears on the next load once it is stored.
    if (logoUrl.empty()) {
        try { ClubLogoSearch().enqueue(opponentText, 0, false); }
        catch (const std::exception& e) {
            std::cerr << "CalendarController: could not queue logo search for " << opponentText
                      << ": " << e.what() << std::endl;
        }
    }

    return logoUrl.empty() ? std::nullopt : std::optional<std::string>(logoUrl);
}

// POST /api/calendar/rsvp — Slice 6 write path (see design doc §6.5.2).
//
// Body: { fh_event_id:int, response:'yes'|'no'|'maybe', note?:string }
//
// Contract:
//   * Session-gated (401 when anonymous).
//   * fh_event_id must resolve to a live fh_events row whose parent
//     gcal_events is NOT tombstoned/cancelled — otherwise 404.
//   * If fh_events.rsvps_open_at IS NOT NULL AND now() < it, return
//     409 with an explanatory body.
//   * Upsert one fh_event_rsvps row (fh_event_id, person_id) →
//     (response, responded_at=now(), created_via='manual').
// GET /api/calendar/roll-call/me?k=<slug> — for the signed-in viewer
// (cookie or Bearer), per game on the card: the people they may answer
// for (themself if expected, each of their children who is) with the
// current answer.  The answer itself goes through POST /calendar/rsvp.
Response CalendarController::handleGetRollCallMe(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;
    const std::string slug = request.getQueryParam("k");
    if (slug.empty() || slug.size() > 64) return jsonError(HttpStatus::BAD_REQUEST, "k required");
    long long eventId = 0;
    try { eventId = std::max(0LL, std::stoll(request.getQueryParam("e"))); } catch (...) {}
    const bool more = eventId > 0 && request.getQueryParam("more") == "1";   // as the public card
    try {
        auto* db = Database::getInstance();
        auto rows = db->query(R"SQL(
            WITH l AS (SELECT team_ids FROM rsvp_roll_call_links WHERE slug = $1),
            me AS (SELECT COALESCE(first_name, '') AS fn FROM persons WHERE id = $2::int),
            fam AS (
              SELECT p.id, COALESCE(p.first_name, '') AS fn, (p.id = $2::int) AS self
                FROM persons p WHERE p.id = $2::int OR fh_is_guardian($2::int, p.id)
            ),
            games AS (
              SELECT fe.id AS fh_event_id, min(ge.starts_at) AS starts_at
                FROM l, fh_events fe
                JOIN gcal_events ge ON ge.id = fe.gcal_event_id
                JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
                JOIN teams t ON t.id = fet.team_id
               WHERE fet.team_id = ANY(l.team_ids)
                 AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
                 AND CASE WHEN $3::bigint > 0 AND NOT $4::boolean
                          -- One event's card (?e=): any kind, as the public card.
                          THEN fe.id = $3::bigint AND ge.ends_at > now()
                          WHEN $4::boolean
                          THEN ge.ends_at > now() AND (fe.id = $3::bigint
                               OR ge.starts_at < fh_event_window_end(t.club_id, t.club_section_id, ge.starts_at, fe.kind))
                          ELSE fe.kind IN ('match', 'intrasquad') AND ge.ends_at > now()
                           AND ge.starts_at < fh_event_window_end(t.club_id, t.club_section_id, ge.starts_at, fe.kind) END
               GROUP BY fe.id
            )
            SELECT g.fh_event_id, f.id AS person_id, f.fn, f.self, rv.response, (SELECT fn FROM me) AS my_fn
              FROM games g
              JOIN fam f ON EXISTS (
                     SELECT 1 FROM fh_event_teams fet
                     JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.person_id = f.id AND tp.removed_at IS NULL
                                         AND fh_roster_row_grants(tp.team_id, tp.invite_only, g.fh_event_id)
                    WHERE fet.fh_event_id = g.fh_event_id)
                 -- Call-up-gated teams (mig 605): an invited player owes
                 -- the roll call an answer like any rostered one.
                 OR fh_event_invited(g.fh_event_id, f.id)
              LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = g.fh_event_id AND rv.person_id = f.id
             ORDER BY g.starts_at, f.self DESC, f.fn)SQL", {slug, std::to_string(personId), std::to_string(eventId), more ? "true" : "false"});
        json games = json::object();
        std::string myFn;
        for (const auto& r : rows) {
            if (myFn.empty() && !r["my_fn"].is_null()) myFn = r["my_fn"].c_str();
            const std::string key = r["fh_event_id"].c_str();
            if (!games.contains(key)) games[key] = json::array();
            games[key].push_back({{"person_id", r["person_id"].as<long long>()}, {"name", r["fn"].c_str()},
                                  {"self", r["self"].as<bool>()},
                                  {"response", r["response"].is_null() ? json(nullptr) : json(r["response"].c_str())}});
        }
        if (myFn.empty()) {
            auto me = db->query("SELECT COALESCE(first_name,'') AS fn FROM persons WHERE id = $1::int", {std::to_string(personId)});
            if (!me.empty()) myFn = me[0]["fn"].c_str();
        }
        return jsonOk({{"person_id", personId}, {"first_name", myFn}, {"games", games}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleGetRollCallMe: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}

Response CalendarController::handlePostRsvp(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;

    json body;
    try {
        body = request.getBody().empty()
            ? json::object()
            : json::parse(request.getBody());
    } catch (const std::exception& e) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         std::string("Invalid JSON: ") + e.what());
    }

    auto fhEventIdOpt = jsonInt(body, "fh_event_id");
    if (!fhEventIdOpt || *fhEventIdOpt <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         "fh_event_id (positive int) required");
    }
    const long long fhEventId = *fhEventIdOpt;

    const std::string response = toLower(jsonStr(body, "response"));
    if (response != "yes" && response != "no" && response != "maybe") {
        return jsonError(HttpStatus::BAD_REQUEST,
                         "response must be 'yes', 'no', or 'maybe'");
    }

    // Optional freeform note — trimmed to 1000 chars like the older
    // RSVP endpoint.  Not persisted in fh_event_rsvps today (no note
    // column per migration 119); accepted for forward-compat with the
    // §6.5.3 profile flow but silently dropped.  Add a note column
    // when the UI actually collects one.
    std::string note = jsonStr(body, "note");
    if (note.size() > 1000) note.resize(1000);

    // Optional: a guardian answering on behalf of their own rostered
    // child rather than themselves (see resolveRsvpTarget). Omitted ->
    // caller RSVPs for themselves, same as before this existed.
    std::optional<long long> requestedPersonId;
    if (auto p = jsonInt(body, "person_id"); p && *p > 0) requestedPersonId = *p;

    try {
        auto* db = Database::getInstance();

        // Existence + liveness check.  We look at the fh_events row
        // AND its gcal_events parent — a tombstoned gcal event must
        // not accept new RSVPs even if the fh_events row survives
        // (per §1.1's "no orphan FH data" corollary this is a bug
        // state, but we're defensive here in case the applier races
        // the sync worker).
        if (auto err = checkRsvpWindowOpen(db, fhEventId)) return *err;

        // For this rollout, the My page is the source of truth for
        // whether the caller should be able to RSVP.  If the event is
        // present in the upcoming payload for that caller, the write
        // path accepts the manual RSVP instead of rejecting it on a
        // separate stale roster gate.
        long long targetPersonId = 0;
        if (auto err = resolveRsvpTarget(db, personId, requestedPersonId, fhEventId, &targetPersonId)) {
            return *err;
        }

        // Dues eligibility (migration 416): at or over the line a member
        // is not eligible for games and practices, so a yes/maybe is
        // refused with the least payment that gets them back under it
        // (message_templates my_dues/rsvp_refused).  A no still goes
        // through so the coach's count stays right.
        if (response != "no") {
            auto dq = db->query(
                "SELECT fh_dues_eligible($2::int, $3::int)         AS ok, "
                "       fh_dues_min_payment_usd($2::int, $3::int)  AS min_payment, "
                "       (SELECT kind FROM fh_events WHERE id = $1::bigint) AS kind",
                {std::to_string(fhEventId), std::to_string(targetPersonId),
                 std::to_string(WelcomeLog::kLighthouseClubId)});
            if (!dq.empty() && !dq[0]["ok"].is_null() && !dq[0]["ok"].as<bool>()) {
                const std::string kind = dq[0]["kind"].is_null() ? "" : dq[0]["kind"].c_str();
                if (kind == "match" || kind == "practice") {
                    char amount[32];
                    std::snprintf(amount, sizeof amount, "$%.2f",
                                  dq[0]["min_payment"].is_null() ? 0.0 : dq[0]["min_payment"].as<double>());
                    MessageCopy copy;
                    const auto msg = copy.render("my_dues", "rsvp_refused", {{"min_payment", amount}});
                    return jsonError(HttpStatus::FORBIDDEN,
                                     msg.ok() ? msg.body : std::string("Not eligible for games and practices."));
                }
            }
        }

        // Upsert.  ON CONFLICT overwrites response, responded_at, and
        // created_via — the manual click always beats an earlier
        // standing/admin insert.
        // Late / leaving early (migration 436).  A key present in the
        // body sets that time (ISO, or null/"" = back to on time); a key
        // absent leaves it as it was, so a plain Go tap never wipes an
        // edited time.  A No clears both — they do not apply.
        auto isoOrEmpty = [&](const char* key) -> std::string {
            if (!body.contains(key) || body[key].is_null()) return "";
            return body[key].is_string() ? body[key].get<std::string>() : "";
        };
        // Both / Playing / Coaching only (mig 688) — stored only for a
        // dual-role person; any other value is ignored.
        std::string roleChoice = body.contains("role_choice") && body["role_choice"].is_string()
                               ? body["role_choice"].get<std::string>() : std::string{};
        if (roleChoice != "both" && roleChoice != "player" && roleChoice != "coach") roleChoice.clear();
        const bool setRoleChoice = !roleChoice.empty();
        const bool setArrive = response == "no" || body.contains("arrive_at");
        const bool setLeave  = response == "no" || body.contains("leave_at");
        const std::string arriveIso = response == "no" ? "" : isoOrEmpty("arrive_at");
        const std::string leaveIso  = response == "no" ? "" : isoOrEmpty("leave_at");
        auto row = db->query(
            "INSERT INTO fh_event_rsvps "
            "    (fh_event_id, person_id, response, responded_at, created_via, arrive_at, leave_at, role_choice, answered_by_person_id) "
            "VALUES ($1::bigint, $2::int, $3, now(), 'manual', "
            "        NULLIF($4, '')::timestamptz, NULLIF($5, '')::timestamptz, "
            "        CASE WHEN fh_event_dual_role($1::bigint, $2::int) THEN NULLIF($8, '') END, $10::int) "
            "ON CONFLICT (fh_event_id, person_id) DO UPDATE "
            "   SET response     = EXCLUDED.response, "
            "       responded_at = EXCLUDED.responded_at, "
            "       created_via  = EXCLUDED.created_via, "
            // mig 729: who tapped it — the player, a parent, or an admin.
            "       answered_by_person_id = EXCLUDED.answered_by_person_id, "
            "       arrive_at    = CASE WHEN $6::boolean THEN EXCLUDED.arrive_at ELSE fh_event_rsvps.arrive_at END, "
            "       leave_at     = CASE WHEN $7::boolean THEN EXCLUDED.leave_at  ELSE fh_event_rsvps.leave_at  END, "
            // mig 688: a dual-role person's hat — kept unless this write names one.
            "       role_choice  = CASE WHEN $9::boolean THEN EXCLUDED.role_choice ELSE fh_event_rsvps.role_choice END "
            "RETURNING id, fh_event_id, person_id, response, created_via, role_choice, "
            "          to_char(responded_at AT TIME ZONE 'UTC', "
            "                  'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS responded_at, "
            "          to_char(arrive_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS arrive_at, "
            "          to_char(leave_at  AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS leave_at, "
            "          to_char(arrive_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS arrive_label, "
            "          to_char(leave_at  AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS leave_label",
            {std::to_string(fhEventId),
             std::to_string(targetPersonId),
             response,
             arriveIso, leaveIso,
             setArrive ? "true" : "false", setLeave ? "true" : "false",
             roleChoice, setRoleChoice ? "true" : "false",
             std::to_string(personId)});

        if (row.empty()) {
            return jsonError(HttpStatus::INTERNAL_SERVER_ERROR,
                             "RSVP write returned no row");
        }
        // Event jobs (mig 625) follow who is actually going: a Going
        // picks up any open job, a Not going hands theirs to the next
        // in line.  Advisory — a refill hiccup must never fail the RSVP.
        try {
            JobsController::ensureAssignments(fhEventId);
        } catch (const std::exception& e) {
            std::cerr << "CalendarController::handlePostRsvp jobs refill: " << e.what() << std::endl;
        }
        // Standby is opt-out (mig 385 tells the alternate so): Not Going
        // takes the player off the game's alternates.  Starters and bench
        // stay — a coach has to fill that spot, so they see it first.
        // Going again later does not put them back; that is the coach's call.
        json standby = nullptr;
        if (response == "no") {
            auto dropped = db->query(
                "DELETE FROM match_lineups ml "
                " USING fh_events fe, players pl "
                " WHERE fe.id = $1::bigint AND ml.match_id = fe.match_id "
                "   AND pl.id = ml.player_id AND pl.person_id = $2::int "
                "   AND ml.zone = 'alternate' "
                "RETURNING ml.player_id, "
                "          (SELECT COALESCE(p.first_name, '') FROM persons p WHERE p.id = pl.person_id) AS first_name",
                {std::to_string(fhEventId), std::to_string(targetPersonId)});
            if (!dropped.empty()) {
                const bool parent = targetPersonId != personId;
                MessageCopy copy;
                const auto msg = copy.render("squad_notice",
                    parent ? "standby_dropped_parent" : "standby_dropped_adult",
                    {{"child", dropped[0]["first_name"].c_str()}});
                standby = {{"player_id", dropped[0]["player_id"].as<long long>()},
                           {"message", msg.body}};
            }
        }

        const auto& r0 = row[0];
        json rsvp = {
            {"id",            r0["id"].as<long long>()},
            {"fh_event_id",   r0["fh_event_id"].as<long long>()},
            {"person_id",     r0["person_id"].as<long long>()},
            {"response",      r0["response"].as<std::string>()},
            {"created_via",   r0["created_via"].as<std::string>()},
            {"responded_at",  r0["responded_at"].as<std::string>()},
            {"arrive_at",     textOrNull(r0, "arrive_at")},
            {"leave_at",      textOrNull(r0, "leave_at")},
            {"arrive_label",  textOrNull(r0, "arrive_label")},
            {"leave_label",   textOrNull(r0, "leave_label")},
            {"role_choice",   textOrNull(r0, "role_choice")},
        };
        // 📲 Text opt-in ask (mig 647): once per event, at most once a day,
        // never after "don't ask" or a STOP — the signed-in person, so a
        // parent answering for a child is the one asked.  The card links
        // to footballhome.org/sms pre-filled; consent is only ever given
        // there.  Never fails the RSVP.
        json optIn = nullptr;
        try {
            auto ask = db->query("SELECT fh_sms_opt_in_should_ask($1::int, $2::bigint) AS ask",
                                 {std::to_string(personId), std::to_string(fhEventId)});
            if (!ask.empty() && ask[0]["ask"].as<bool>()) {
                db->query("INSERT INTO sms_opt_in_asks (person_id, fh_event_id) VALUES ($1::int, $2::bigint) "
                          "ON CONFLICT (person_id, fh_event_id) DO NOTHING",
                          {std::to_string(personId), std::to_string(fhEventId)});
                auto ph = db->query(
                    "SELECT phone_number FROM person_phones WHERE person_id = $1::int AND can_receive_sms "
                    " ORDER BY is_primary DESC, id LIMIT 1", {std::to_string(personId)});
                const std::string phone = ph.empty() ? "" : ph[0]["phone_number"].c_str();
                const auto minted = MagicLinkService::mint(personId, "sms", phone, 0);   // "" → /sms falls back to the phone on file
                const std::string link = MagicLinkService::publicBaseUrl() + "/sms?t=" + minted.token;
                // The card's words ride along (message_templates kind
                // sms_opt_in_ask) so #my, Game Center and /rc share them.
                MessageCopy copy;
                json words = json::object();
                for (const char* tier : {"title", "body", "yes", "later", "never"})
                    words[tier] = copy.render("sms_opt_in_ask", tier, {{"phone", phone}}).body;
                optIn = {{"fh_event_id", fhEventId}, {"url", link}, {"phone", phone}, {"copy", words}};
            }
        } catch (const std::exception& e) {
            std::cerr << "CalendarController::handlePostRsvp opt-in ask: " << e.what() << std::endl;
        }
        // 📝 Going but not on the league's roster (mig 725): the same gap
        // check Game Center runs (fh_event_registration_gaps); the player
        // — only when answering for themselves — gets the league's form
        // (or the "waiting on the league" words once they've submitted).
        // Never fails the RSVP.
        json regAsk = nullptr;
        if (response == "yes" && targetPersonId == personId) {
            try {
                auto gap = db->query(
                    "SELECT g.player_done, g.reason, e.league, COALESCE(e.opponent, '') AS opponent, "
                    "       to_char(ge.starts_at AT TIME ZONE 'America/New_York', 'Dy FMMM/FMDD') AS when_label, "
                    "       (SELECT cf.url FROM club_forms cf "
                    "         WHERE cf.club_id = $2::int AND cf.is_active "
                    "           AND cf.code = substring(m.body from '\\{form:([A-Za-z0-9_]+)\\}')) AS url "
                    "  FROM fh_event_registration_gaps($1::bigint, $2::int) g "
                    "  JOIN fh_events e ON e.id = $1::bigint "
                    "  JOIN gcal_events ge ON ge.id = e.gcal_event_id "
                    "  JOIN league_registration_forms lrf ON lrf.league_label = e.league "
                    "  JOIN message_templates m ON m.id = lrf.message_template_id "
                    " WHERE g.person_id = $3::int "
                    "   AND fh_event_counts_as_player($1::bigint, $3::int)",   // a coach-player who picked Coaching isn't asked
                    {std::to_string(fhEventId), std::to_string(WelcomeLog::kLighthouseClubId), std::to_string(personId)});
                if (!gap.empty()) {
                    const auto& g = gap[0];
                    const bool waiting = g["player_done"].as<bool>();
                    const std::string url = g["url"].is_null() ? "" : g["url"].c_str();
                    if (waiting || !url.empty()) {
                        const MessageCopy::Tokens tokens = {
                            {"league", g["league"].c_str()}, {"opponent", g["opponent"].c_str()},
                            {"when", g["when_label"].c_str()}};
                        MessageCopy copy;
                        json words = json::object();
                        const std::string bodyTier = waiting ? "waiting_body"
                            : (std::string(g["reason"].c_str()) == "calldown_cap_full" ? "calldown_body" : "body");
                        words["title"] = copy.render("reg_ask", waiting ? "waiting_title" : "title", tokens).body;
                        words["body"]  = copy.render("reg_ask", bodyTier, tokens).body;
                        for (const char* tier : {"fill", "later", "ok"})
                            words[tier] = copy.render("reg_ask", tier, tokens).body;
                        regAsk = {{"fh_event_id", fhEventId}, {"waiting", waiting},
                                  {"url", waiting ? json(nullptr) : json(url)}, {"copy", words}};
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "CalendarController::handlePostRsvp reg ask: " << e.what() << std::endl;
            }
        }
        return jsonOk({{"rsvp", rsvp}, {"standby_dropped", standby}, {"sms_opt_in", optIn}, {"reg_ask", regAsk}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handlePostRsvp: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleDeleteRsvp(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;

    json body;
    try {
        body = request.getBody().empty()
            ? json::object()
            : json::parse(request.getBody());
    } catch (const std::exception& e) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         std::string("Invalid JSON: ") + e.what());
    }

    auto fhEventIdOpt = jsonInt(body, "fh_event_id");
    if (!fhEventIdOpt || *fhEventIdOpt <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         "fh_event_id (positive int) required");
    }
    const long long fhEventId = *fhEventIdOpt;

    // Same optional guardian target as the POST — clearing your kid's
    // RSVP goes through the same ownership check as setting one.
    std::optional<long long> requestedPersonId;
    if (auto p = jsonInt(body, "person_id"); p && *p > 0) requestedPersonId = *p;

    try {
        auto* db = Database::getInstance();
        if (auto err = checkRsvpWindowOpen(db, fhEventId)) return *err;

        long long targetPersonId = 0;
        if (auto err = resolveRsvpTarget(db, personId, requestedPersonId, fhEventId, &targetPersonId)) {
            return *err;
        }

        auto row = db->query(
            "DELETE FROM fh_event_rsvps "
            " WHERE fh_event_id = $1::bigint AND person_id = $2::int "
            "RETURNING id",
            {std::to_string(fhEventId), std::to_string(targetPersonId)});

        if (row.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "no RSVP to clear");
        }
        // Cleared answer = out of the going pool — give their job away
        // (see handlePostRsvp; advisory for the same reason).
        try {
            JobsController::ensureAssignments(fhEventId);
        } catch (const std::exception& e) {
            std::cerr << "CalendarController::handleDeleteRsvp jobs refill: " << e.what() << std::endl;
        }
        return jsonOk({{"cleared", true}, {"person_id", targetPersonId}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleDeleteRsvp: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleGetEventAttendance(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    // View-as (?asPersonId): can_mark and the roster answer for the person
    // being viewed, so an admin looking at a player's #my sees the
    // player's page — no staff door (owner 2026-09-25).  Reads only; the
    // POST beside this never impersonates.
    long long personId = gate.personId;
    if (auto err = applyImpersonation(request, personId, &personId)) return *err;

    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    }

    auto* db = Database::getInstance();
    try {
        auto evRows = db->query(
            "SELECT 1 FROM fh_events WHERE id = $1::bigint",
            {std::to_string(fhEventId)});
        if (evRows.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        }

        const EventAccess::Tier tier = EventAccess::tierFor(db, personId, fhEventId);
        const bool canMark = tier >= EventAccess::Tier::Coach;

        // Roster for every team attached to this event, players (team_persons)
        // unioned with coaches (team_coaches) — same pattern as the rsvps_json
        // subquery in handleGetUpcoming, so coaches can be checked in too, not
        // just players. Left-joined to the current attendance mark.
        // DISTINCT ON (combined.person_id) collapses a person who's on more
        // than one attached team, or who is both a player and a coach
        // (ORDER BY is_coach ASC prefers the player row on that overlap);
        // nested so we can still sort alphabetically outside the DISTINCT
        // ON's forced person_id order.
        auto rows = db->query(
            "SELECT person_id, first_name, last_name, is_coach, status, marked_at "
            "  FROM ( "
            "    SELECT DISTINCT ON (combined.person_id) "
            "           combined.person_id, combined.first_name, combined.last_name, "
            "           combined.is_coach, "
            "           fea.status, "
            "           to_char(fea.marked_at AT TIME ZONE 'UTC', "
            "                   'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS marked_at "
            "      FROM ( "
            "        SELECT p.id AS person_id, p.first_name, p.last_name, false AS is_coach "
            "          FROM fh_event_teams fet "
            "          JOIN team_persons tp ON tp.team_id = fet.team_id "
            "                              AND tp.removed_at IS NULL "
            "          JOIN persons p ON p.id = tp.person_id "
            "         WHERE fet.fh_event_id = $1::bigint "
            "        UNION ALL "
            "        SELECT p.id, p.first_name, p.last_name, true "
            "          FROM fh_event_teams fet "
            "          JOIN team_coaches tc ON tc.team_id = fet.team_id "
            "                              AND tc.ended_at IS NULL "
            "          JOIN coaches co ON co.id = tc.coach_id "
            "          JOIN persons p ON p.id = co.person_id "
            "         WHERE fet.fh_event_id = $1::bigint "
            "          AND NOT fh_coach_off_schedule(p.id, tc.team_id, fet.fh_event_id) "
            "        UNION ALL "
            // 🔁 Covering it / 🟢 its slot is their session (migs 1640, 1643) — checked in as a coach.
            "        SELECT p.id, p.first_name, p.last_name, true "
            "          FROM fh_event_extra_coaches($1::bigint) xc "
            "          JOIN persons p ON p.id = xc.person_id "
            "         WHERE NOT EXISTS (SELECT 1 FROM fh_event_teams fet3 "
            "                             JOIN team_coaches tc3 ON tc3.team_id = fet3.team_id AND tc3.ended_at IS NULL "
            "                            WHERE fet3.fh_event_id = $1::bigint AND tc3.coach_id = xc.coach_id) "
            "        UNION ALL "
            // 🙋 Volunteers working it (Physio / Streaming, mig 5395) — checked in with the staff.
            "        SELECT p.id, p.first_name, p.last_name, true "
            "          FROM fh_event_volunteer_people($1::bigint) vp "
            "          JOIN persons p ON p.id = vp.person_id "
            "        UNION ALL "
            // Invited call-ups / play-downs (migration 355) show up for check-in too.
            "        SELECT p.id, p.first_name, p.last_name, false "
            "          FROM fh_event_invites i "
            "          JOIN persons p ON p.id = i.person_id "
            "         WHERE i.fh_event_id = $1::bigint AND i.revoked_at IS NULL "
            "      ) combined "
            "      LEFT JOIN fh_event_attendance fea "
            "             ON fea.fh_event_id = $1::bigint "
            "            AND fea.person_id   = combined.person_id "
            "     ORDER BY combined.person_id, combined.is_coach ASC "
            "  ) roster "
            " ORDER BY roster.last_name, roster.first_name, roster.person_id",
            {std::to_string(fhEventId)});

        json roster = json::array();
        for (const auto& row : rows) {
            roster.push_back({
                {"person_id",  row["person_id"].as<long long>()},
                {"first_name", textOrNull(row, "first_name")},
                {"last_name",  textOrNull(row, "last_name")},
                {"is_coach",   row["is_coach"].as<bool>()},
                {"status",     textOrNull(row, "status")},
                {"marked_at",  textOrNull(row, "marked_at")},
            });
        }
        // can_set_rsvp: an admin may answer for anyone (POST /rsvp with
        // person_id, resolveRsvpTarget).  Both flags derive from viewer_tier
        // (EventAccess) and stay for screens not yet on the viewer classes.
        const bool canSetRsvp = tier == EventAccess::Tier::Admin;
        // me_person_id: whose card is the caller's own (after view-as) — Event
        // Center puts ✓/✗ + "your answer" on it for anyone (owner 2026-11-06).
        return jsonOk({{"fh_event_id", fhEventId}, {"viewer_tier", EventAccess::name(tier)},
                       {"can_mark", canMark}, {"can_set_rsvp", canSetRsvp},
                       {"me_person_id", personId}, {"roster", roster}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleGetEventAttendance: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handlePostEventAttendance(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;

    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    }

    json body;
    try {
        body = request.getBody().empty()
            ? json::object()
            : json::parse(request.getBody());
    } catch (const std::exception& e) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         std::string("Invalid JSON: ") + e.what());
    }

    auto targetPersonIdOpt = jsonInt(body, "person_id");
    if (!targetPersonIdOpt || *targetPersonIdOpt <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "person_id (positive int) required");
    }
    const long long targetPersonId = *targetPersonIdOpt;

    const std::string status = toLower(jsonStr(body, "status"));
    if (status != "present" && status != "absent" &&
        status != "late"    && status != "excused") {
        return jsonError(HttpStatus::BAD_REQUEST,
                         "status must be 'present', 'absent', 'late', or 'excused'");
    }

    auto* db = Database::getInstance();
    try {
        auto evRows = db->query(
            "SELECT 1 FROM fh_events WHERE id = $1::bigint",
            {std::to_string(fhEventId)});
        if (evRows.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        }

        if (!EventAccess::canCoach(db, personId, fhEventId)) {
            return jsonError(HttpStatus::FORBIDDEN,
                             "Only a coach of this event's team(s) or a club admin "
                             "can mark attendance.");
        }

        // The target must be a player OR coach on one of the event's
        // teams — otherwise a coach could mark attendance for an
        // arbitrary person_id outside the event's roster/staff.
        auto rosterCheck = db->query(
            "SELECT EXISTS ( "
            "  SELECT 1 FROM fh_event_teams fet "
            "  JOIN team_persons tp ON tp.team_id = fet.team_id "
            "                      AND tp.removed_at IS NULL "
            "  WHERE fet.fh_event_id = $1::bigint AND tp.person_id = $2::int "
            "  UNION ALL "
            "  SELECT 1 FROM fh_event_teams fet "
            "  JOIN team_coaches tc ON tc.team_id = fet.team_id "
            "                      AND tc.ended_at IS NULL "
            "  JOIN coaches co ON co.id = tc.coach_id "
            "  WHERE fet.fh_event_id = $1::bigint AND co.person_id = $2::int "
            "  UNION ALL "
            "  SELECT 1 WHERE fh_event_invited($1::bigint, $2::int) "
            "  UNION ALL "
            "  SELECT 1 WHERE fh_event_volunteering($1::bigint, $2::int) "   // 🙋 mig 5395
            "  UNION ALL "
            "  SELECT 1 FROM fh_event_extra_coaches($1::bigint) xc WHERE xc.person_id = $2::int "
            ") AS on_roster",
            {std::to_string(fhEventId), std::to_string(targetPersonId)});
        if (rosterCheck.empty() || !rosterCheck[0]["on_roster"].as<bool>()) {
            return jsonError(HttpStatus::BAD_REQUEST,
                             "person is not on the roster/staff for this event");
        }

        const std::string markedByUserId = resolveUserId(db, personId);

        auto row = db->query(
            "INSERT INTO fh_event_attendance "
            "    (fh_event_id, person_id, status, marked_by_user_id, marked_at) "
            "VALUES ($1::bigint, $2::int, $3, NULLIF($4, '')::int, now()) "
            "ON CONFLICT (fh_event_id, person_id) DO UPDATE "
            "   SET status            = EXCLUDED.status, "
            "       marked_by_user_id = EXCLUDED.marked_by_user_id, "
            "       marked_at         = EXCLUDED.marked_at "
            "RETURNING id, fh_event_id, person_id, status, "
            "          to_char(marked_at AT TIME ZONE 'UTC', "
            "                  'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS marked_at",
            {std::to_string(fhEventId), std::to_string(targetPersonId),
             status, markedByUserId});

        if (row.empty()) {
            return jsonError(HttpStatus::INTERNAL_SERVER_ERROR,
                             "attendance write returned no row");
        }
        const auto& r0 = row[0];
        json attendance = {
            {"id",           r0["id"].as<long long>()},
            {"fh_event_id",  r0["fh_event_id"].as<long long>()},
            {"person_id",    r0["person_id"].as<long long>()},
            {"status",       r0["status"].as<std::string>()},
            {"marked_at",    r0["marked_at"].as<std::string>()},
        };
        return jsonOk({{"attendance", attendance}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handlePostEventAttendance: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleDeleteEventAttendance(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;

    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    }

    json body;
    try {
        body = request.getBody().empty()
            ? json::object()
            : json::parse(request.getBody());
    } catch (const std::exception& e) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         std::string("Invalid JSON: ") + e.what());
    }

    auto targetPersonIdOpt = jsonInt(body, "person_id");
    if (!targetPersonIdOpt || *targetPersonIdOpt <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "person_id (positive int) required");
    }
    const long long targetPersonId = *targetPersonIdOpt;

    auto* db = Database::getInstance();
    try {
        auto evRows = db->query(
            "SELECT 1 FROM fh_events WHERE id = $1::bigint",
            {std::to_string(fhEventId)});
        if (evRows.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        }

        if (!EventAccess::canCoach(db, personId, fhEventId)) {
            return jsonError(HttpStatus::FORBIDDEN,
                             "Only a coach of this event's team(s) or a club admin "
                             "can mark attendance.");
        }

        auto row = db->query(
            "DELETE FROM fh_event_attendance "
            " WHERE fh_event_id = $1::bigint AND person_id = $2::int "
            "RETURNING id",
            {std::to_string(fhEventId), std::to_string(targetPersonId)});

        if (row.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "no attendance mark to clear");
        }
        return jsonOk({{"cleared", true}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleDeleteEventAttendance: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// ── Invites (fh_event_invites, migration 355) ────────────────────────
//
// A game is tagged with its own squad only. Anyone else who might play
// — a youth club-pass call-up (fh_event_callups) or a men's player from
// another squad in the section (APSL ⇄ Liga 1 ⇄ Reserves) — is let in
// one at a time by a coach or admin. The invite row is what grants
// visibility, the guardian Go/No row, the coach-list row, and the RSVP
// / attendance eligibility; the magic link is how the player hears.

namespace {

long long extractPersonIdFromInvitePath(const std::string& path) {
    const std::string marker = "/invites/";
    auto pos = path.find(marker);
    if (pos == std::string::npos) return 0;
    auto start = pos + marker.size();
    auto end = path.find_first_of("/?", start);
    const std::string seg = end == std::string::npos ? path.substr(start) : path.substr(start, end - start);
    try { return std::stoll(seg); } catch (...) { return 0; }
}

// Player-facing description of the game for the invite text: squad
// label + opponent + local time. Never the raw gcal title.
struct InviteEventInfo {
    std::string teamLabel;   // "U10 Travel" / "Liga 1"
    std::string opponent;
    std::string whenEt;      // "Sat Sep 19, 10:00 AM"
    std::string kind;
    std::string category;    // 'boys' | 'mens' | ...
};

std::optional<InviteEventInfo> loadInviteEventInfo(Database* db, long long fhEventId) {
    auto rows = db->query(
        "SELECT COALESCE(fe.opponent, '') AS opponent, fe.kind, COALESCE(fe.category, '') AS category, "
        "       to_char(COALESCE(fe.start_at, ge.starts_at) AT TIME ZONE 'America/New_York', "
        "               'Dy Mon FMDD, FMHH12:MI AM') AS when_et, "
        "       COALESCE((SELECT string_agg("
        "                   COALESCE(NULLIF(btrim(regexp_replace(t.label, '^[^[:alnum:]]+', '')), ''), t.name::text), "
        "                   ' / ' ORDER BY t.id) "
        "                   FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id "
        "                  WHERE fet.fh_event_id = fe.id), '') AS team_label "
        "  FROM fh_events fe JOIN gcal_events ge ON ge.id = fe.gcal_event_id "
        " WHERE fe.id = $1::bigint",
        {std::to_string(fhEventId)});
    if (rows.empty()) return std::nullopt;
    InviteEventInfo info;
    info.opponent  = rows[0]["opponent"].c_str();
    info.kind      = rows[0]["kind"].c_str();
    info.category  = rows[0]["category"].c_str();
    info.whenEt    = rows[0]["when_et"].c_str();
    info.teamLabel = rows[0]["team_label"].c_str();
    return info;
}

} // namespace

// GET /calendar/events/:fhEventId/sides — who is on which bib colour for a
// pickup (sides) or a practice (groups).  Rows live in match_lineups keyed
// on fh_event_id (migration 316); the colours are squad_colors rows
// (migration 372).  Same people as the attendance roster — players, coaches
// (they play pickup too) and invited call-ups — each with their RSVP so the
// screen can lead with who is actually coming.
Response CalendarController::handleGetEventSides(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;

    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    }

    auto* db = Database::getInstance();
    try {
        auto evRows = db->query(
            "SELECT 1 FROM fh_events WHERE id = $1::bigint",
            {std::to_string(fhEventId)});
        if (evRows.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        }

        const bool canEdit = EventAccess::canCoach(db, personId, fhEventId);

        json colors = json::array();
        for (const auto& row : db->query(
                 "SELECT code, label, hex FROM squad_colors "
                 " WHERE is_active ORDER BY sort_order, code")) {
            colors.push_back({
                {"code",  row["code"].c_str()},
                {"label", row["label"].c_str()},
                {"hex",   row["hex"].c_str()},
            });
        }

        auto rows = db->query(R"SQL(
            SELECT roster.person_id, roster.first_name, roster.last_name, roster.is_coach,
                   rv.response AS rsvp, ml.squad_color
              FROM (
                -- A player wins over a coach row for the same person; a
                -- coach-only person is flagged so the sides keep them apart
                -- (owner 2026-10-06: coaches never inside a player count).
                SELECT DISTINCT ON (combined.person_id) combined.*
                  FROM (
                    SELECT p.id AS person_id, p.first_name, p.last_name, false AS is_coach
                      FROM fh_event_teams fet
                      JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL
                      JOIN persons p ON p.id = tp.person_id
                     WHERE fet.fh_event_id = $1::bigint
                    UNION ALL
                    SELECT p.id, p.first_name, p.last_name, true
                      FROM fh_event_teams fet
                      JOIN team_coaches tc ON tc.team_id = fet.team_id AND tc.ended_at IS NULL
                      JOIN coaches co ON co.id = tc.coach_id
                      JOIN persons p ON p.id = co.person_id
                     WHERE fet.fh_event_id = $1::bigint
                       AND NOT fh_coach_off_schedule(p.id, tc.team_id, fet.fh_event_id)
                    UNION ALL
                    -- 🔁 covering it / 🟢 its slot is their session (migs 1640, 1643)
                    SELECT p.id, p.first_name, p.last_name, true
                      FROM fh_event_extra_coaches($1::bigint) xc
                      JOIN persons p ON p.id = xc.person_id
                    UNION ALL
                    SELECT p.id, p.first_name, p.last_name, false
                      FROM fh_event_invites i
                      JOIN persons p ON p.id = i.person_id
                     WHERE i.fh_event_id = $1::bigint AND i.revoked_at IS NULL
                  ) combined
                 ORDER BY combined.person_id, combined.is_coach
              ) roster
              LEFT JOIN fh_event_rsvps rv
                     ON rv.fh_event_id = $1::bigint AND rv.person_id = roster.person_id
              LEFT JOIN players pl ON pl.person_id = roster.person_id
              LEFT JOIN match_lineups ml
                     ON ml.fh_event_id = $1::bigint AND ml.player_id = pl.id
             ORDER BY roster.last_name, roster.first_name, roster.person_id)SQL",
            {std::to_string(fhEventId)});

        json players = json::array();
        for (const auto& row : rows) {
            players.push_back({
                {"person_id",   row["person_id"].as<long long>()},
                {"first_name",  textOrNull(row, "first_name")},
                {"last_name",   textOrNull(row, "last_name")},
                {"rsvp",        textOrNull(row, "rsvp")},
                {"squad_color", textOrNull(row, "squad_color")},
                {"is_coach",    row["is_coach"].as<bool>()},
            });
        }
        return jsonOk({{"fh_event_id", fhEventId}, {"can_edit", canEdit},
                       {"colors", colors}, {"players", players}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleGetEventSides: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// ─── Cone setups (mig 559) ──────────────────────────────────────────────────
// Owner 2026-10-09: "for each practice a choice of setup of cones … this is
// the 1st config of field and we would use it for all sessions kids and
// men".  A setup is cone_setups + its cone_setup_areas (rectangles in yards
// inside the part of the pitch it uses); the page places the cones along
// the edges every cone_spacing_yd.  fh_events.cone_setup_id is the
// practice's choice, NULL = the default.
namespace {
json coneSetupJson(Database* db, const pqxx::row& r) {
    json out = {{"id", r["id"].as<long long>()}, {"code", std::string(r["code"].c_str())}, {"name", std::string(r["name"].c_str())},
                {"description", std::string(r["description"].c_str())},
                {"pitch_length_yd", r["pitch_length_yd"].as<double>()}, {"pitch_width_yd", r["pitch_width_yd"].as<double>()},
                {"area_length_yd", r["area_length_yd"].as<double>()}, {"area_width_yd", r["area_width_yd"].as<double>()},
                {"area_anchor", std::string(r["area_anchor"].c_str())}, {"cone_spacing_yd", r["cone_spacing_yd"].as<double>()},
                {"is_default", r["is_default"].as<bool>()}, {"areas", json::array()}};
    for (const auto& a : db->query("SELECT id, label, x_yd, y_yd, w_yd, h_yd FROM cone_setup_areas WHERE cone_setup_id = $1::int ORDER BY sort_order, id",
                                   {std::to_string(r["id"].as<long long>())}))
        out["areas"].push_back({{"id", a["id"].as<long long>()}, {"label", std::string(a["label"].c_str())},
                                {"x", a["x_yd"].as<double>()}, {"y", a["y_yd"].as<double>()}, {"w", a["w_yd"].as<double>()}, {"h", a["h_yd"].as<double>()}});
    return out;
}
const char* kConeSetupCols = "id, code, name, description, pitch_length_yd, pitch_width_yd, area_length_yd, area_width_yd, area_anchor, cone_spacing_yd, is_default";
} // namespace

// GET /calendar/events/:fhEventId/cone-setup
//   { fh_event_id, can_edit, chosen_id, setup: {…} | null, setups: [{…}] }
Response CalendarController::handleGetEventConeSetup(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    auto* db = Database::getInstance();
    try {
        auto ev = db->query("SELECT cone_setup_id FROM fh_events WHERE id = $1::bigint", {std::to_string(fhEventId)});
        if (ev.empty()) return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        const bool chosen = !ev[0]["cone_setup_id"].is_null();
        json setups = json::array(); json setup = nullptr;
        for (const auto& r : db->query(std::string("SELECT ") + kConeSetupCols + " FROM cone_setups WHERE is_active ORDER BY sort_order, id")) {
            json j = coneSetupJson(db, r);
            if ((chosen && r["id"].as<long long>() == ev[0]["cone_setup_id"].as<long long>()) || (!chosen && r["is_default"].as<bool>())) setup = j;
            setups.push_back(j);
        }
        return jsonOk({{"fh_event_id", fhEventId}, {"can_edit", EventAccess::canCoach(db, gate.personId, fhEventId)},
                       {"chosen_id", chosen ? json(ev[0]["cone_setup_id"].as<long long>()) : json(nullptr)}, {"setup", setup}, {"setups", setups}});
    } catch (const std::exception& e) { std::cerr << "[cone-setup get] " << e.what() << std::endl; return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what()); }
}

// POST /calendar/events/:fhEventId/cone-setup  { cone_setup_id | null }
// null = back to the default.  Coach of the event's team(s) or admin.
Response CalendarController::handlePostEventConeSetup(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    json body;
    try { body = request.getBody().empty() ? json::object() : json::parse(request.getBody()); }
    catch (const std::exception& e) { return jsonError(HttpStatus::BAD_REQUEST, std::string("Invalid JSON: ") + e.what()); }
    auto* db = Database::getInstance();
    try {
        if (db->query("SELECT 1 FROM fh_events WHERE id = $1::bigint", {std::to_string(fhEventId)}).empty()) return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        if (!EventAccess::canCoach(db, gate.personId, fhEventId)) return jsonError(HttpStatus::FORBIDDEN, "Only a coach of this event's team(s) or a club admin can pick the cone setup.");
        auto idOpt = jsonInt(body, "cone_setup_id");
        if (idOpt && *idOpt > 0) {
            if (db->query("SELECT 1 FROM cone_setups WHERE id = $1::int AND is_active", {std::to_string(*idOpt)}).empty()) return jsonError(HttpStatus::BAD_REQUEST, "no such cone setup");
            db->query("UPDATE fh_events SET cone_setup_id = $2::int, updated_at = now() WHERE id = $1::bigint", {std::to_string(fhEventId), std::to_string(*idOpt)});
        } else {
            db->query("UPDATE fh_events SET cone_setup_id = NULL, updated_at = now() WHERE id = $1::bigint", {std::to_string(fhEventId)});
        }
        return handleGetEventConeSetup(request);
    } catch (const std::exception& e) { std::cerr << "[cone-setup post] " << e.what() << std::endl; return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what()); }
}

// POST /calendar/events/:fhEventId/sides  { person_id, squad_color | null }
// Puts one person on a colour, or takes them off (null).  Coach of the
// event's team(s) or admin only.
Response CalendarController::handlePostEventSide(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId = gate.personId;

    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    }

    json body;
    try {
        body = request.getBody().empty()
            ? json::object()
            : json::parse(request.getBody());
    } catch (const std::exception& e) {
        return jsonError(HttpStatus::BAD_REQUEST,
                         std::string("Invalid JSON: ") + e.what());
    }

    auto targetPersonIdOpt = jsonInt(body, "person_id");
    if (!targetPersonIdOpt || *targetPersonIdOpt <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "person_id (positive int) required");
    }
    const long long targetPersonId = *targetPersonIdOpt;
    const std::string color = toLower(jsonStr(body, "squad_color"));

    auto* db = Database::getInstance();
    try {
        auto evRows = db->query(
            "SELECT 1 FROM fh_events WHERE id = $1::bigint",
            {std::to_string(fhEventId)});
        if (evRows.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "fh_event not found");
        }
        if (!EventAccess::canCoach(db, personId, fhEventId)) {
            return jsonError(HttpStatus::FORBIDDEN,
                             "Only a coach of this event's team(s) or a club admin "
                             "can set sides.");
        }

        if (color.empty()) {
            // Off every side.  A game's lineup row (match_id set) keeps its
            // squad/starter meaning and only loses the colour; an
            // event-only row has no other meaning and goes.
            db->query(
                "UPDATE match_lineups ml SET squad_color = NULL "
                "  FROM players pl "
                " WHERE pl.person_id = $2::int AND ml.player_id = pl.id "
                "   AND ml.fh_event_id = $1::bigint",
                {std::to_string(fhEventId), std::to_string(targetPersonId)});
            db->query(
                "DELETE FROM match_lineups ml USING players pl "
                " WHERE pl.person_id = $2::int AND ml.player_id = pl.id "
                "   AND ml.fh_event_id = $1::bigint "
                "   AND ml.match_id IS NULL AND ml.squad_color IS NULL",
                {std::to_string(fhEventId), std::to_string(targetPersonId)});
            return jsonOk({{"fh_event_id", fhEventId}, {"person_id", targetPersonId},
                           {"squad_color", nullptr}});
        }

        auto colorRows = db->query(
            "SELECT 1 FROM squad_colors WHERE code = $1 AND is_active", {color});
        if (colorRows.empty()) {
            return jsonError(HttpStatus::BAD_REQUEST, "unknown squad_color");
        }

        // Same roster rule as attendance; the team the row hangs off is the
        // person's own among the event's teams, else the event's first.
        auto teamRows = db->query(R"SQL(
            SELECT COALESCE(
                     (SELECT fet.team_id FROM fh_event_teams fet
                        JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL
                       WHERE fet.fh_event_id = $1::bigint AND tp.person_id = $2::int
                       ORDER BY fet.team_id LIMIT 1),
                     (SELECT fet.team_id FROM fh_event_teams fet
                       WHERE fet.fh_event_id = $1::bigint
                         AND ( EXISTS (SELECT 1 FROM team_coaches tc
                                         JOIN coaches co ON co.id = tc.coach_id
                                        WHERE tc.team_id = fet.team_id AND tc.ended_at IS NULL
                                          AND co.person_id = $2::int)
                               OR fh_event_invited($1::bigint, $2::int) )
                       ORDER BY fet.team_id LIMIT 1)
                   ) AS team_id)SQL",
            {std::to_string(fhEventId), std::to_string(targetPersonId)});
        if (teamRows.empty() || teamRows[0]["team_id"].is_null()) {
            return jsonError(HttpStatus::BAD_REQUEST,
                             "person is not on the roster/staff for this event");
        }
        const std::string teamId = std::to_string(teamRows[0]["team_id"].as<long long>());

        // match_lineups hangs off players; a coach or a new call-up may not
        // have that row yet.
        db->query(
            "INSERT INTO players (person_id) VALUES ($1::int) "
            "ON CONFLICT (person_id) DO NOTHING",
            {std::to_string(targetPersonId)});

        db->query(R"SQL(
            INSERT INTO match_lineups (fh_event_id, match_id, player_id, team_id, is_starter, squad_color)
            SELECT $1::bigint, fe.match_id, pl.id, $3::int, false, $4
              FROM fh_events fe, players pl
             WHERE fe.id = $1::bigint AND pl.person_id = $2::int
            ON CONFLICT (fh_event_id, player_id) WHERE fh_event_id IS NOT NULL
            DO UPDATE SET squad_color = EXCLUDED.squad_color)SQL",
            {std::to_string(fhEventId), std::to_string(targetPersonId), teamId, color});

        return jsonOk({{"fh_event_id", fhEventId}, {"person_id", targetPersonId},
                       {"squad_color", color}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handlePostEventSide: "
                  << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /calendar/events/:id/registration-gaps — Going players rostered on
// the game's team but not yet on the league's official roster, each with
// that league's registration nudge (fh_event_registration_gaps, mig 638;
// the form per league is league_registration_forms).  Owner 2026-10-22:
// "if a player is set going to a game and NOT on official roster yet then
// there should be on game center a quick send registration link".  Event
// coach or admin only — it carries contacts.  A league with no form row
// (youth, Tri County) answers an empty list.  Mig 645: for a list-checked
// league (CASA) the league's own list decides and Going invitees count —
// an APSL call-down only while the call-down cap is full (reason
// calldown_cap_full); league_list is the list's pull state.
Response CalendarController::handleGetRegistrationGaps(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    try {
        auto* db = Database::getInstance();
        if (!EventAccess::canCoach(db, gate.personId, fhEventId)) {
            return jsonError(HttpStatus::FORBIDDEN, "Only coaches and admins can see registration gaps");
        }
        json rows = json::array();
        for (const auto& r : db->query(
                "SELECT * FROM fh_event_registration_gaps($1::bigint, $2::int)",
                {std::to_string(fhEventId), std::to_string(WelcomeLog::kLighthouseClubId)})) {
            rows.push_back({
                {"person_id",    r["person_id"].as<long long>()},
                {"first_name",   textOrNull(r, "first_name")},
                {"last_name",    textOrNull(r, "last_name")},
                {"status_code",  textOrNull(r, "status_code")},
                {"status_label", textOrNull(r, "status_label")},
                {"player_done",  !r["player_done"].is_null() && r["player_done"].as<bool>()},
                {"phone",        textOrNull(r, "phone")},
                {"email",        textOrNull(r, "email")},
                {"form_label",   textOrNull(r, "form_label")},
                {"subject",      textOrNull(r, "subject")},
                {"body",         textOrNull(r, "body")},
                {"reason",       textOrNull(r, "reason")}});
        }
        // The league's own list the check ran on (mig 645) — Game Center
        // re-pulls it on open and says loudly when the pull failed.
        // Every list (mig 1011: APSL = Active + Reserve); league_list stays
        // the first one for older readers.
        json list = nullptr;
        json lists = json::array();
        for (const auto& r : db->query(
                "SELECT source_id, team_id, league_label, system, last_fetch_ok, last_fetch_note, names, matched, "
                "       to_char(last_fetched_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS last_fetched_at, "
                "       to_char(names_pulled_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS names_pulled_at "
                "  FROM fh_event_league_list($1::bigint)", {std::to_string(fhEventId)})) {
            json one = {{"source_id",       r["source_id"].as<long long>()},
                    {"team_id",         r["team_id"].as<long long>()},
                    {"league",          textOrNull(r, "league_label")},
                    {"system",          textOrNull(r, "system")},
                    {"ok",              r["last_fetch_ok"].is_null() ? json(nullptr) : json(r["last_fetch_ok"].as<bool>())},
                    {"note",            textOrNull(r, "last_fetch_note")},
                    {"fetched_at",      textOrNull(r, "last_fetched_at")},
                    {"names_pulled_at", textOrNull(r, "names_pulled_at")},
                    {"names",           r["names"].as<long long>()},
                    {"matched",         r["matched"].as<long long>()}};
            if (list.is_null()) list = one;
            lists.push_back(std::move(one));
        }
        return jsonOk({{"gaps", rows}, {"league_list", list}, {"league_lists", lists}});
    } catch (const std::exception& e) {
        std::cerr << "[registration-gaps] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// POST /calendar/events/:id/registration-gaps/text {person_id} — the
// registration gap's league form sent from the club number (mig 647):
// event coach or admin, the player must be a current gap and opted in;
// Game Center's card shows sent → delivered (purpose reg_link:<event>).
Response CalendarController::handlePostRegistrationGapText(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    json body;
    try { body = json::parse(request.getBody()); }
    catch (...) { return jsonError(HttpStatus::BAD_REQUEST, "invalid JSON body"); }
    const auto target = jsonInt(body, "person_id");
    if (!target || *target <= 0) return jsonError(HttpStatus::BAD_REQUEST, "person_id required");
    try {
        auto* db = Database::getInstance();
        if (!EventAccess::canCoach(db, gate.personId, fhEventId))
            return jsonError(HttpStatus::FORBIDDEN, "Only coaches and admins can text registration links");
        auto g = db->query(
            "SELECT g.phone, g.body, g.player_done, fh_sms_consented_at(g.person_id) IS NOT NULL AS consented "
            "  FROM fh_event_registration_gaps($1::bigint, $2::int) g WHERE g.person_id = $3::int",
            {std::to_string(fhEventId), std::to_string(WelcomeLog::kLighthouseClubId), std::to_string(*target)});
        if (g.empty()) return jsonError(HttpStatus::CONFLICT, "That player has no registration gap on this game.");
        if (g[0]["player_done"].as<bool>()) return jsonError(HttpStatus::CONFLICT, "They already submitted — waiting on the league.");
        if (!g[0]["consented"].as<bool>()) return jsonError(HttpStatus::CONFLICT, "not_opted_in");
        const std::string phone = textOrNull(g[0], "phone").is_null() ? "" : g[0]["phone"].c_str();
        if (phone.empty()) return jsonError(HttpStatus::CONFLICT, "No mobile number on file.");
        MessageCopy copy;
        const auto sent = TwilioService::getInstance().sendSms(
            TwilioService::normalizeUs(phone), copy.clubSms(g[0]["body"].c_str()),
            "reg_link:" + std::to_string(fhEventId), *target, 0);
        if (!sent.ok) return jsonError(HttpStatus::BAD_GATEWAY, "The club text did not go out: " + sent.error);
        return jsonOk({{"sent", true}, {"sid", sent.sid}});
    } catch (const std::exception& e) {
        std::cerr << "[registration-gap-text] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// POST /calendar/sms-opt-in-ask {fh_event_id, answer} — the RSVP ask
// card's answer (mig 647): opened (went to /sms), later, never.
Response CalendarController::handlePostSmsOptInAsk(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    json body;
    try { body = json::parse(request.getBody()); }
    catch (...) { return jsonError(HttpStatus::BAD_REQUEST, "invalid JSON body"); }
    const auto ev = jsonInt(body, "fh_event_id");
    const std::string answer = body.value("answer", std::string{});
    if (!ev || *ev <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");
    if (answer != "opened" && answer != "later" && answer != "never")
        return jsonError(HttpStatus::BAD_REQUEST, "answer must be opened, later or never");
    try {
        Database::getInstance()->query(
            "UPDATE sms_opt_in_asks SET answer = $3, answered_at = now() "
            " WHERE person_id = $1::int AND fh_event_id = $2::bigint",
            {std::to_string(gate.personId), std::to_string(*ev), answer});
        return jsonOk({{"answer", answer}});
    } catch (const std::exception& e) {
        std::cerr << "[sms-opt-in-ask] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleGetEventInvites(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId  = gate.personId;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");

    try {
        auto* db = Database::getInstance();
        const bool canInvite = EventAccess::canCoach(db, personId, fhEventId);
        if (!canInvite) {
            return jsonError(HttpStatus::FORBIDDEN, "Only coaches and admins can invite players");
        }

        json invites = json::array();
        for (const auto& row : db->query(
                "SELECT i.person_id, p.first_name, p.last_name, ft.name AS from_team, i.from_team_id, "
                "       EXISTS (SELECT 1 FROM person_team_sees a JOIN fh_event_teams fet2 "
                "                 ON fet2.team_id = a.team_id AND fet2.fh_event_id = i.fh_event_id "
                "                WHERE a.person_id = i.person_id AND a.sees AND a.ended_at IS NULL) AS auto_invite, "
                // ↔ Call In (mig 637): rostered on this game's team as a
                // same-level invite-only player — Game Center's chip.
                "       EXISTS (SELECT 1 FROM fh_event_teams fet3 JOIN team_persons tp3 "
                "                 ON tp3.team_id = fet3.team_id AND tp3.person_id = i.person_id "
                "                AND tp3.removed_at IS NULL AND tp3.invite_only AND tp3.call_in "
                "                WHERE fet3.fh_event_id = i.fh_event_id) AS call_in, "
                "       i.channel, i.contact, er.response, p.parent_person_id, "
                "       fh_event_invite_badge(i.fh_event_id, i.person_id)::text AS badge, "   // mig 1069
                "       fh_person_official_lists(i.person_id)::text AS official_lists, "   // mig 1174
                // Every recipient separately (mig 682): the player, or each
                // parent of a kid — the 📇 Contact popup's WHO list.
                "       (SELECT jsonb_agg(jsonb_build_object( "
                "                 'recipient_person_id', m.recipient_person_id, "
                "                 'name',  NULLIF(trim(COALESCE(rp.first_name, '') || ' ' || COALESCE(rp.last_name, '')), ''), "
                "                 'phone', fh_recipient_phone(m.recipient_person_id, p.id), "
                "                 'email', fh_recipient_email(m.recipient_person_id, p.id)) ORDER BY m.ord) "
                "          FROM fh_message_recipients(p.id) m JOIN persons rp ON rp.id = m.recipient_person_id)::text AS recipients, "
                "       to_char(i.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at, "
                // player_id folds a Going call-up into the Game Center
                // lineup pool (owner 2026-10-16: "the call ups if they say
                // going to show in lineup"); phone/email put the contact on
                // their card like everyone else's.
                "       (SELECT pl.id FROM players pl WHERE pl.person_id = i.person_id ORDER BY pl.id LIMIT 1) AS player_id, "
                "       COALESCE((SELECT phone_number FROM person_phones WHERE person_id = p.id AND can_receive_sms = true "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1), "
                "                (SELECT phone_number FROM person_phones WHERE person_id = p.parent_person_id AND can_receive_sms = true "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1)) AS phone, "
                "       COALESCE((SELECT email FROM person_emails WHERE person_id = p.id "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1), "
                "                (SELECT email FROM person_emails WHERE person_id = p.parent_person_id "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1)) AS email "
                "  FROM fh_event_invites i "
                "  JOIN persons p ON p.id = i.person_id "
                "  LEFT JOIN teams ft ON ft.id = i.from_team_id "
                "  LEFT JOIN fh_event_rsvps er ON er.fh_event_id = i.fh_event_id AND er.person_id = i.person_id "
                " WHERE i.fh_event_id = $1::bigint AND i.revoked_at IS NULL "
                " ORDER BY p.last_name, p.first_name, p.id",
                {std::to_string(fhEventId)})) {
            invites.push_back({
                {"person_id",        row["person_id"].as<long long>()},
                {"first_name",       textOrNull(row, "first_name")},
                {"last_name",        textOrNull(row, "last_name")},
                {"from_team",        textOrNull(row, "from_team")},
                {"from_team_id",     row["from_team_id"].is_null() ? json(nullptr) : json(row["from_team_id"].as<long long>())},
                {"auto",             !row["auto_invite"].is_null() && row["auto_invite"].as<bool>()},
                {"call_in",          !row["call_in"].is_null() && row["call_in"].as<bool>()},
                {"channel",          textOrNull(row, "channel")},
                {"contact",          textOrNull(row, "contact")},
                {"response",         textOrNull(row, "response")},
                {"parent_person_id", row["parent_person_id"].is_null() ? json(nullptr) : json(row["parent_person_id"].as<long long>())},
                {"created_at",       textOrNull(row, "created_at")},
                {"player_id",        row["player_id"].is_null() ? json(nullptr) : json(row["player_id"].as<long long>())},
                {"phone",            textOrNull(row, "phone")},
                {"email",            textOrNull(row, "email")},
                {"recipients",       parseJsonArray(row, "recipients")},
                {"official_lists",   parseJsonArray(row, "official_lists")},
                {"badge",            row["badge"].is_null() ? json(nullptr) : json::parse(row["badge"].c_str(), nullptr, false)},
            });
        }

        json candidates = json::array();
        for (const auto& row : db->query(
                "SELECT c.person_id, p.first_name, p.last_name, c.from_team_id, c.from_team_name, "
                "       c.single_age, c.basis, p.parent_person_id, "
                // Every recipient separately (mig 682): the player, or each
                // parent of a kid — the 📇 Contact popup's WHO list.
                "       (SELECT jsonb_agg(jsonb_build_object( "
                "                 'recipient_person_id', m.recipient_person_id, "
                "                 'name',  NULLIF(trim(COALESCE(rp.first_name, '') || ' ' || COALESCE(rp.last_name, '')), ''), "
                "                 'phone', fh_recipient_phone(m.recipient_person_id, p.id), "
                "                 'email', fh_recipient_email(m.recipient_person_id, p.id)) ORDER BY m.ord) "
                "          FROM fh_message_recipients(p.id) m JOIN persons rp ON rp.id = m.recipient_person_id)::text AS recipients, "
                "       EXISTS (SELECT 1 FROM person_team_sees a JOIN fh_event_teams fet2 "
                "                 ON fet2.team_id = a.team_id AND fet2.fh_event_id = $1::bigint "
                "                WHERE a.person_id = c.person_id AND a.sees AND a.ended_at IS NULL) AS auto_invite, "
                "       COALESCE((SELECT phone_number FROM person_phones "
                "                  WHERE person_id = p.id AND can_receive_sms = true "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1), "
                "                (SELECT phone_number FROM person_phones "
                "                  WHERE person_id = p.parent_person_id AND can_receive_sms = true "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1)) AS phone, "
                "       COALESCE((SELECT email FROM person_emails WHERE person_id = p.id "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1), "
                "                (SELECT email FROM person_emails WHERE person_id = p.parent_person_id "
                "                  ORDER BY is_primary DESC, id ASC LIMIT 1)) AS email "
                "       , fh_person_official_lists(c.person_id)::text AS official_lists "   // mig 1174
                "  FROM fh_event_invite_candidates($1::bigint) c "
                "  JOIN persons p ON p.id = c.person_id "
                " ORDER BY c.from_team_name, p.last_name, p.first_name, p.id",
                {std::to_string(fhEventId)})) {
            candidates.push_back({
                {"person_id",        row["person_id"].as<long long>()},
                {"first_name",       textOrNull(row, "first_name")},
                {"last_name",        textOrNull(row, "last_name")},
                {"from_team_id",     row["from_team_id"].is_null() ? json(nullptr) : json(row["from_team_id"].as<long long>())},
                {"from_team",        textOrNull(row, "from_team_name")},
                {"single_age",       row["single_age"].is_null() ? json(nullptr) : json(row["single_age"].as<int>())},
                {"basis",            textOrNull(row, "basis")},
                {"auto",             !row["auto_invite"].is_null() && row["auto_invite"].as<bool>()},
                {"parent_person_id", row["parent_person_id"].is_null() ? json(nullptr) : json(row["parent_person_id"].as<long long>())},
                {"phone",            textOrNull(row, "phone")},
                {"email",            textOrNull(row, "email")},
                {"recipients",       parseJsonArray(row, "recipients")},
                {"official_lists",   parseJsonArray(row, "official_lists")},
            });
        }

        // League squad caps that apply to this event (migs 616/617): `used`
        // counts call-downs IN THE SAVED LINEUP (starters + bench), because
        // that is what the rule binds — invites and Going answers are
        // unlimited (owner 2026-10-20).
        json caps = json::array();
        for (const auto& row : db->query(R"SQL(
                SELECT t.name AS from_team, c.from_team_id, c.to_team_id, c.max_per_event,
                       -- mig 1527: by the official rosters (fh_calldown_from)
                       (SELECT count(DISTINCT pe.id) FROM fh_events fe
                          JOIN match_lineups ml ON ml.match_id = fe.match_id
                          JOIN players pl ON pl.id = ml.player_id
                          JOIN persons pe ON pe.id = pl.person_id
                         WHERE fe.id = $1::bigint AND fe.match_id IS NOT NULL
                           AND ml.zone IN ('starter', 'bench')
                           AND fh_calldown_from(c.to_team_id, pe.id) = c.from_team_id) AS used
                  FROM team_invite_caps c
                  JOIN teams t ON t.id = c.from_team_id
                 WHERE EXISTS (SELECT 1 FROM fh_event_teams fet
                                WHERE fet.fh_event_id = $1::bigint AND fet.team_id = c.to_team_id))SQL",
                {std::to_string(fhEventId)})) {
            caps.push_back({{"from_team",    textOrNull(row, "from_team")},
                            {"from_team_id", row["from_team_id"].as<long long>()},
                            {"to_team_id",   row["to_team_id"].as<long long>()},
                            {"max",          row["max_per_event"].as<long long>()},
                            {"used",         row["used"].as<long long>()}});
        }

        // ⛔ Suspended for this game (mig 1077): Game Center's own section,
        // out of No Response and the lineup.
        json suspended = json::array();
        for (const auto& row : db->query(
                "SELECT DISTINCT tp.person_id FROM fh_event_teams fet "
                "  JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL "
                " WHERE fet.fh_event_id = $1::bigint AND fh_event_suspended($1::bigint, tp.person_id)",
                {std::to_string(fhEventId)}))
            suspended.push_back(row["person_id"].as<long long>());
        return jsonOk({{"fh_event_id", fhEventId}, {"can_invite", true},
                       {"invites", invites}, {"candidates", candidates}, {"caps", caps},
                       {"suspended", suspended}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleGetEventInvites: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handlePostEventInvite(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId  = gate.personId;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    if (fhEventId <= 0) return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id required");

    json body;
    try { body = json::parse(request.getBody()); }
    catch (...) { return jsonError(HttpStatus::BAD_REQUEST, "invalid JSON body"); }
    const auto targetOpt = jsonInt(body, "person_id");
    if (!targetOpt || *targetOpt <= 0) return jsonError(HttpStatus::BAD_REQUEST, "person_id required");
    const long long targetPersonId = *targetOpt;
    std::string channel = body.value("channel", std::string("copy"));
    if (channel != "sms" && channel != "email" && channel != "copy") {
        return jsonError(HttpStatus::BAD_REQUEST, "channel must be sms, email or copy");
    }
    std::string contact = body.value("contact", std::string(""));
    if (channel != "copy" && contact.empty()) {
        return jsonError(HttpStatus::BAD_REQUEST, "contact required for sms/email");
    }

    try {
        auto* db = Database::getInstance();
        if (!EventAccess::canCoach(db, personId, fhEventId)) {
            return jsonError(HttpStatus::FORBIDDEN, "Only coaches and admins can invite players");
        }

        // Who is this, and may they be invited here? Either a fresh
        // candidate (derived) or an existing open invite (re-send).
        auto who = db->query(
            "SELECT p.first_name, p.last_name, p.parent_person_id, "
            "       c.from_team_id, c.from_team_name, "
            "       i.from_team_id AS inv_from_team_id, ft.name AS inv_from_team_name, "
            "       (c.person_id IS NOT NULL) AS is_candidate, (i.id IS NOT NULL) AS already, "
            // 🪑 mig 1607: a Reserve / Inactive on the event's own team is called up the same way.
            "       EXISTS (SELECT 1 FROM fh_event_teams fet "
            "                 JOIN team_persons tp ON tp.team_id = fet.team_id AND tp.removed_at IS NULL "
            "                 JOIN squad_statuses ss ON ss.id = tp.squad_status_id AND ss.code IN ('inactive', 'standby') "
            "                WHERE fet.fh_event_id = $1::bigint AND tp.person_id = p.id) AS on_reserve "
            "  FROM persons p "
            "  LEFT JOIN fh_event_invite_candidates($1::bigint) c ON c.person_id = p.id "
            "  LEFT JOIN fh_event_invites i ON i.fh_event_id = $1::bigint AND i.person_id = p.id AND i.revoked_at IS NULL "
            "  LEFT JOIN teams ft ON ft.id = i.from_team_id "
            " WHERE p.id = $2::int",
            {std::to_string(fhEventId), std::to_string(targetPersonId)});
        if (who.empty()) return jsonError(HttpStatus::NOT_FOUND, "Person not found");
        const auto& w = who[0];
        const bool isCandidate = w["is_candidate"].as<bool>();
        const bool already     = w["already"].as<bool>();
        const bool onReserve   = w["on_reserve"].as<bool>();
        if (!isCandidate && !already && !onReserve) {
            return jsonError(HttpStatus::FORBIDDEN,
                             "That player is not eligible to be invited to this game "
                             "(rostered already, wrong age or program, or another section).");
        }
        const std::string firstName = w["first_name"].is_null() ? "" : w["first_name"].c_str();
        // Every parent gets their own invite message and link (mig 682);
        // the invite row itself stays one per player — it is what lets the
        // call-up see the game — and records the first recipient.
        struct InviteRecipient { long long personId; std::string first, phone, email; };
        std::vector<InviteRecipient> recipients;
        for (const auto& r : db->query(
                "SELECT m.recipient_person_id, COALESCE(rp.first_name, '') AS fn, "
                "       fh_recipient_phone(m.recipient_person_id, $1::int) AS phone, "
                "       fh_recipient_email(m.recipient_person_id, $1::int) AS email "
                "  FROM fh_message_recipients($1::int) m JOIN persons rp ON rp.id = m.recipient_person_id "
                " ORDER BY m.ord", {std::to_string(targetPersonId)}))
            recipients.push_back({r["recipient_person_id"].as<long long>(), r["fn"].c_str(),
                                  r["phone"].is_null() ? "" : r["phone"].c_str(),
                                  r["email"].is_null() ? "" : r["email"].c_str()});
        if (body.contains("recipient_person_ids") && body["recipient_person_ids"].is_array()) {
            std::vector<InviteRecipient> want;
            for (const auto& v : body["recipient_person_ids"]) {
                auto it = std::find_if(recipients.begin(), recipients.end(), [&](const InviteRecipient& r) {
                    return v.is_number_integer() && r.personId == v.get<long long>(); });
                if (it == recipients.end()) return jsonError(HttpStatus::BAD_REQUEST, "recipient_person_ids must be this player's parents");
                want.push_back(*it);
            }
            recipients = want;
        }
        if (recipients.empty()) return jsonError(HttpStatus::NOT_FOUND, "Person not found");
        const bool youth = recipients[0].personId != targetPersonId;
        // One recipient keeps the contact the caller chose; with two parents
        // each one's own number / email comes from the DB.
        if (recipients.size() == 1 && !contact.empty()) {
            (channel == "email" ? recipients[0].email : recipients[0].phone) = contact;
        }
        const long long recipientPersonId = recipients[0].personId;
        if (channel != "copy") contact = channel == "email" ? recipients[0].email : recipients[0].phone;
        const std::string fromTeamId = !w["from_team_id"].is_null() ? std::string(w["from_team_id"].c_str())
                                     : !w["inv_from_team_id"].is_null() ? std::string(w["inv_from_team_id"].c_str()) : "";
        const std::string fromTeamName = !w["from_team_name"].is_null() ? std::string(w["from_team_name"].c_str())
                                       : !w["inv_from_team_name"].is_null() ? std::string(w["inv_from_team_name"].c_str()) : "";

        // Invites are deliberately UNCAPPED (owner 2026-10-20: "we should be
        // able to have more than 2 calls out and more than 2 set going") —
        // the team_invite_caps rule binds the LINEUP, not the invite list
        // (EligibilityController's lineup PUT + the tap guards).

        const auto info = loadInviteEventInfo(db, fhEventId);
        if (!info) return jsonError(HttpStatus::NOT_FOUND, "Event not found");

        const std::string adminUserIdStr = resolveUserId(db, personId);
        const long long adminUserId = adminUserIdStr.empty() ? 0 : std::stoll(adminUserIdStr);

        auto ins = db->query(
            // one-game sees yes (mig 1450)
            "INSERT INTO event_person_sees "
            "    (fh_event_id, person_id, sees, from_team_id, recipient_person_id, set_by_user_id, channel, contact) "
            "VALUES ($1::bigint, $2::int, true, NULLIF($3, '')::int, $4::int, NULLIF($5, '')::int, $6, NULLIF($7, '')) "
            "ON CONFLICT (fh_event_id, person_id) DO UPDATE "
            "   SET sees = true, channel = EXCLUDED.channel, contact = COALESCE(EXCLUDED.contact, event_person_sees.contact), "
            "       from_team_id = COALESCE(EXCLUDED.from_team_id, event_person_sees.from_team_id), "
            "       recipient_person_id = EXCLUDED.recipient_person_id, set_by_user_id = EXCLUDED.set_by_user_id "
            "RETURNING id, to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at",
            {std::to_string(fhEventId), std::to_string(targetPersonId), fromTeamId,
             std::to_string(recipientPersonId), adminUserIdStr, channel, contact});

        // ── Copy ── message_templates kind 'event_invite' / 'event_invite_sms',
        // tier adult|parent (migration 366).  Player-facing: squad + kind
        // label + opponent + time, never the gcal title.
        std::string kindLabel;
        {
            auto k = db->query("SELECT player_label FROM fh_event_kind_labels WHERE kind = $1", {info->kind});
            if (!k.empty()) kindLabel = k[0]["player_label"].c_str();
        }
        MessageCopy copy;
        const std::string tier = youth ? "parent" : "adult";
        json invite = {
            {"person_id",  targetPersonId},
            {"first_name", firstName},
            {"last_name",  w["last_name"].is_null() ? "" : w["last_name"].c_str()},
            {"from_team",  fromTeamName.empty() ? json(nullptr) : json(fromTeamName)},
            {"channel",    channel},
            {"contact",    contact.empty() ? json(nullptr) : json(contact)},
            {"response",   nullptr},
            {"created_at", ins.empty() ? json(nullptr) : json(std::string(ins[0]["created_at"].c_str()))},
        };
        json sends = json::array();
        for (const auto& rcp : recipients) {
            const std::string theirContact = channel == "email" ? rcp.email : channel == "sms" ? rcp.phone : std::string{};
            if (channel != "copy" && theirContact.empty()) continue;
            // Magic link for the RECIPIENT (each parent for youth).
            // magic_link_tokens only knows sms/email; a copied link is minted as sms.
            const auto minted = MagicLinkService::mint(rcp.personId, channel == "email" ? "email" : "sms",
                                                       theirContact, adminUserId);
            const MessageCopy::Tokens tokens = {
                {"first", youth ? rcp.first : firstName}, {"child", youth ? firstName : std::string{}},
                {"team", info->teamLabel}, {"from_team", fromTeamName}, {"kind", kindLabel},
                {"opponent", info->kind == "match" ? info->opponent : std::string{}},
                {"when", info->whenEt}, {"link", minted.url},
            };
            const auto email = copy.render("event_invite", tier, tokens);
            const auto sms   = copy.render("event_invite_sms", tier, tokens);
            if (!email.ok() || !sms.ok())
                return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "event_invite template missing (migration 366)");
            json one = {
                {"url",        minted.url},
                {"expires_at", minted.expiresIso},
                {"invite",     invite},
                {"sms_body",   copy.withSmsLinkHint(sms.body)},
                {"recipient_person_id", rcp.personId},
                {"token_id",            minted.tokenId},   // FH Texter "opened" marks
                {"recipient_name",      youth ? rcp.first : firstName},
                {"contact",             theirContact},
            };
            copy.addComposeHrefs(one, channel, theirContact, email.subject, email.body, sms.body);
            sends.push_back(std::move(one));
        }
        if (sends.empty())
            return jsonError(HttpStatus::CONFLICT, channel == "email" ? "No email on file." : "No mobile number on file.");
        // Top level = the first send (callers that predate mig 682).
        json out = sends[0];
        out["sends"] = sends;
        Response r(HttpStatus::CREATED, out.dump());
        r.setHeader("Content-Type", "application/json; charset=utf-8");
        return r;
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handlePostEventInvite: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleDeleteEventInvite(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    const long long personId  = gate.personId;
    const long long fhEventId = extractEventIdFromAttendancePath(request.getPath());
    const long long targetPersonId = extractPersonIdFromInvitePath(request.getPath());
    if (fhEventId <= 0 || targetPersonId <= 0) {
        return jsonError(HttpStatus::BAD_REQUEST, "fh_event_id and person_id required");
    }
    try {
        auto* db = Database::getInstance();
        if (!EventAccess::canCoach(db, personId, fhEventId)) {
            return jsonError(HttpStatus::FORBIDDEN, "Only coaches and admins can revoke invites");
        }
        const std::string userId = resolveUserId(db, personId);
        // one-game sees no (mig 1450): beats a standing call-down or the
        // list for this game only
        auto rows = db->query(
            "SELECT 1 FROM fh_event_invites WHERE fh_event_id = $1::bigint AND person_id = $2::int",
            {std::to_string(fhEventId), std::to_string(targetPersonId)});
        db->query(
            "INSERT INTO event_person_sees (fh_event_id, person_id, sees, set_by_user_id, note) "
            "VALUES ($1::bigint, $2::int, false, NULLIF($3, '')::int, 'taken off this game') "
            "ON CONFLICT (fh_event_id, person_id) DO UPDATE SET sees = false, set_by_user_id = EXCLUDED.set_by_user_id, "
            "       note = EXCLUDED.note, channel = NULL, contact = NULL, created_at = now()",
            {std::to_string(fhEventId), std::to_string(targetPersonId), userId});
        return jsonOk({{"fh_event_id", fhEventId}, {"person_id", targetPersonId},
                       {"revoked", !rows.empty()}});
    } catch (const std::exception& e) {
        std::cerr << "CalendarController::handleDeleteEventInvite: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// ─── GET /api/calendar/drive-times (mig 526) ────────────────────────────────
// What #my needs to tell whether two Going answers can both be kept: each
// location text → its place, the driving minutes between places (filled by
// scripts/drive-times.js from the calendar sync) and the club's policy for
// turning a raw drive time into "can you make it".  Owner 2026-10-05: "take
// into account drive times to show that player has a conflict … obviously
// if event is at same place there is no conflict".
// GET /calendar/field-clashes?days=120 — every instant from today at which
// the games on one facility need more than one field (fh_field_clashes,
// mig 532: a game's share of the field comes from its team's format in
// field_formats; mig 634: or from the facility's layout in force at
// kick-off, fh_event_field_share).  Each clash lists the games running together with their
// format; a team without a field_size is marked unknown.  #calendar shows
// them in a strip, and the all-clear date when there are none.
Response CalendarController::handleGetFieldClashes(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    int days = 120;
    if (request.hasQueryParam("days")) {
        try { days = std::stoi(request.getQueryParam("days")); } catch (...) { days = 120; }
        if (days < 1) days = 1;
        if (days > 366) days = 366;
    }
    try {
        auto* db = Database::getInstance();
        const std::string d = std::to_string(days);
        json out = {{"days", days}, {"clashes", json::array()}};
        auto through = db->query("SELECT to_char((now() AT TIME ZONE 'America/New_York')::date + $1::int, 'Dy Mon FMDD') AS t", {d});
        out["through"] = through.empty() ? "" : through[0]["t"].c_str();
        auto rows = db->query(
            "SELECT facility_id, facility, at_instant, total_share, fh_event_ids::text AS ids, "
            "       to_char(at_instant AT TIME ZONE 'America/New_York', 'Dy Mon FMDD') AS day_label, "
            "       to_char(at_instant AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS time_label, "
            "       to_char(at_instant AT TIME ZONE 'America/New_York', 'YYYY-MM-DD') AS day "
            "  FROM fh_field_clashes(date_trunc('day', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York', now() + ($1::int || ' days')::interval) "
            " ORDER BY at_instant, facility_id", {d});
        for (const auto& r : rows) {
            json clash = {{"facility_id", r["facility_id"].as<long long>()}, {"facility", r["facility"].c_str()},
                          {"day", r["day"].c_str()}, {"day_label", r["day_label"].c_str()}, {"time_label", r["time_label"].c_str()},
                          {"total_share", r["total_share"].as<double>()}, {"games", json::array()}};
            // The games in the set, in kick-off order, each with its format.
            auto games = db->query(
                "SELECT fe.id, ge.summary, fe.opponent, fe.is_home, "
                "       to_char(ge.starts_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS starts, "
                "       to_char(ge.ends_at   AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS ends, "
                "       (SELECT string_agg(t.name, ' + ' ORDER BY t.board_sort_order NULLS LAST, t.id) FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id WHERE fet.fh_event_id = fe.id) AS teams, "
                "       (SELECT ff.label FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id JOIN field_formats ff ON ff.players_per_side = t.field_size WHERE fet.fh_event_id = fe.id ORDER BY ff.field_share DESC LIMIT 1) AS format, "
                "       fh_event_field_share(fe.id) AS share, "
                "       EXISTS (SELECT 1 FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id WHERE fet.fh_event_id = fe.id AND t.field_size IS NULL) "
                "         OR NOT EXISTS (SELECT 1 FROM fh_event_teams fet WHERE fet.fh_event_id = fe.id) AS unknown "
                "  FROM fh_events fe JOIN gcal_events ge ON ge.id = fe.gcal_event_id "
                " WHERE fe.id = ANY($1::bigint[]) ORDER BY ge.starts_at, fe.id", {r["ids"].c_str()});
            for (const auto& g : games) {
                clash["games"].push_back({{"fh_event_id", g["id"].as<long long>()}, {"summary", g["summary"].is_null() ? "" : g["summary"].c_str()},
                                          {"opponent", g["opponent"].is_null() ? "" : g["opponent"].c_str()},
                                          {"is_home", g["is_home"].is_null() ? json(nullptr) : json(g["is_home"].as<bool>())},
                                          {"starts", g["starts"].c_str()}, {"ends", g["ends"].c_str()},
                                          {"teams", g["teams"].is_null() ? "" : g["teams"].c_str()},
                                          {"format", g["format"].is_null() ? "" : g["format"].c_str()},
                                          {"share", g["share"].as<double>()}, {"unknown", g["unknown"].as<bool>()}});
            }
            out["clashes"].push_back(clash);
        }
        return jsonOk(out);
    } catch (const std::exception& e) {
        std::cerr << "[calendar field-clashes] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

// GET /calendar/schedule-mismatches — games from today on where the calendar
// and the league's own schedule disagree (mig 5415 fh_schedule_mismatches:
// kickoff differs, field differs, a league game missing from the calendar,
// a game the league called off still on it).  Owner 12/06, after Liga 1 v
// Phoenix SCM sat at 2:00 PM against CASA's 10:30 AM until the morning of
// the game: "add the check that flags mismatches".  The server-readable
// league feeds are re-read in the background first (X-Sync: the page draws
// again when a pull changed the fixtures); GotSport / TeamSnap sources are
// as of their last Chrome read.  #calendar shows the rows in a red strip.
Response CalendarController::handleGetScheduleMismatches(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    try {
        auto* db = Database::getInstance();
        for (const auto& r : db->query(
                "SELECT DISTINCT league_label AS l FROM league_fixture_sources "
                " WHERE is_active AND team_id IS NOT NULL AND system NOT IN ('gotsport', 'teamsnap') ORDER BY 1"))
            LeagueFixtureSync::refreshLeagueInBackground(r["l"].c_str());
        json out = {{"mismatches", json::array()}};
        auto rows = db->query(
            "SELECT m.team, m.league_label, m.state, m.time_differs, m.field_differs, m.fh_event_id, m.fixture_id, "
            "       COALESCE(m.official_status, '') AS official_status, "
            "       COALESCE(m.official_home, '') AS official_home, COALESCE(m.official_away, '') AS official_away, "
            "       COALESCE(NULLIF(concat_ws(', ', m.official_venue, NULLIF(m.official_address, '')), ''), '') AS official_field, "
            "       COALESCE(m.calendar_title, '') AS calendar_title, COALESCE(m.calendar_location, '') AS calendar_field, "
            "       COALESCE(m.schedule_url, '') AS schedule_url, "
            "       to_char(COALESCE(m.official_at, m.calendar_at) AT TIME ZONE 'America/New_York', 'Dy Mon FMDD') AS day_label, "
            "       COALESCE(to_char(m.official_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM'), '') AS official_time, "
            "       COALESCE(to_char(m.calendar_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM'), '') AS calendar_time, "
            "       COALESCE(to_char(m.source_read_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD FMHH12:MI AM'), '') AS read_label "
            "  FROM fh_schedule_mismatches() m");
        for (const auto& r : rows) {
            out["mismatches"].push_back({
                {"team", r["team"].c_str()}, {"league", r["league_label"].c_str()}, {"state", r["state"].c_str()},
                {"time_differs", r["time_differs"].as<bool>()}, {"field_differs", r["field_differs"].as<bool>()},
                {"fh_event_id", r["fh_event_id"].is_null() ? json(nullptr) : json(r["fh_event_id"].as<long long>())},
                {"fixture_id", r["fixture_id"].as<long long>()},
                {"official_status", r["official_status"].c_str()},
                {"official_home", r["official_home"].c_str()}, {"official_away", r["official_away"].c_str()},
                {"official_field", r["official_field"].c_str()}, {"official_time", r["official_time"].c_str()},
                {"calendar_title", r["calendar_title"].c_str()}, {"calendar_field", r["calendar_field"].c_str()},
                {"calendar_time", r["calendar_time"].c_str()}, {"day_label", r["day_label"].c_str()},
                {"schedule_url", r["schedule_url"].c_str()}, {"read_label", r["read_label"].c_str()}});
        }
        return jsonOk(out);
    } catch (const std::exception& e) {
        std::cerr << "[calendar schedule-mismatches] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response CalendarController::handleGetDriveTimes(const Request& request) {
    auto gate = requireSession(request);
    if (gate.error) return *gate.error;
    try {
        auto* db = Database::getInstance();
        json out = {{"policy", nullptr}, {"places", json::object()}, {"minutes", json::object()}};
        auto pol = db->query("SELECT traffic_factor, buffer_minutes, same_place_minutes, round_to_minutes FROM schedule_conflict_policies ORDER BY club_id LIMIT 1");
        if (!pol.empty())
            out["policy"] = {{"traffic_factor", pol[0]["traffic_factor"].as<double>()}, {"buffer_minutes", pol[0]["buffer_minutes"].as<int>()},
                             {"same_place_minutes", pol[0]["same_place_minutes"].as<double>()}, {"round_to_minutes", pol[0]["round_to_minutes"].as<int>()}};
        for (const auto& r : db->query("SELECT id, location FROM event_places WHERE latitude IS NOT NULL"))
            out["places"][r["location"].c_str()] = r["id"].as<long long>();
        // minutes["<from>-<to>"] — a few hundred pairs at most.
        for (const auto& r : db->query("SELECT from_place_id, to_place_id, minutes FROM place_drive_times"))
            out["minutes"][std::string(r["from_place_id"].c_str()) + "-" + r["to_place_id"].c_str()] = r["minutes"].as<double>();
        return jsonOk(out);
    } catch (const std::exception& e) {
        std::cerr << "[calendar drive-times] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}


