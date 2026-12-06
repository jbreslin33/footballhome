#include "MagicLinkAuthController.h"

#include "../core/Crypto.h"
#include "../database/Database.h"
#include "../models/MessageCopy.h"
#include "../services/MagicLinkService.h"
#include "../services/SessionService.h"
#include "../third_party/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <regex>
#include <sstream>
#include <stdexcept>

using nlohmann::json;

namespace {

// Mirror of the Node PUBLIC_BASE_URL: env override, default to prod,
// trailing slashes stripped.  Evaluated lazily and cached because the
// env doesn't change at runtime.
const std::string& publicBaseUrl() { return MagicLinkService::publicBaseUrl(); }

// JSON helpers — `j.value()` throws on type mismatch, so we wrap the
// common int/string extractions with explicit handling that mirrors
// Node's loose `parseInt` / `String(...)` coercions.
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

std::string trim(std::string s) {
    auto issp = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!s.empty() && issp(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && issp(static_cast<unsigned char>(s.back())))  s.pop_back();
    return s;
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Pull just the first IP out of an X-Forwarded-For chain (may be
// "client, proxy1, proxy2").  Matches the Node `.split(',')[0].trim()`.
// Club/super admin, or the person behind this user is an active coach
// (team_coaches.ended_at IS NULL) of at least one team. Same "who may
// act for others" line canManageTeam draws, minus the per-team scope:
// a coach reminding from #my may be looking at any event's roster.
bool callerMayMint(long long userId) {
    try {
        auto* db = Database::getInstance();
        auto rows = db->query(
            "SELECT EXISTS ("
            "         SELECT 1 FROM admins a "
            "         JOIN admin_levels al ON al.id = a.admin_level_id "
            "        WHERE a.user_id = $1::int AND al.name IN ('club','super')) "
            "    OR EXISTS ("
            "         SELECT 1 FROM users u "
            "         JOIN coaches co ON co.person_id = u.person_id "
            "         JOIN team_coaches tc ON tc.coach_id = co.id AND tc.ended_at IS NULL "
            "        WHERE u.id = $1::int) AS ok",
            {std::to_string(userId)});
        return !rows.empty() && rows[0]["ok"].as<bool>();
    } catch (const std::exception& e) {
        std::cerr << "[callerMayMint] " << e.what() << std::endl;
        return false;
    }
}

std::string firstForwardedIp(const std::string& xff) {
    const std::size_t comma = xff.find(',');
    return trim(xff.substr(0, comma == std::string::npos ? xff.size() : comma));
}

Response htmlError(HttpStatus s, const std::string& msg) {
    Response r(s, msg);
    r.setHeader("Content-Type", "text/plain; charset=utf-8");
    return r;
}

Response jsonError(HttpStatus s, const std::string& message) {
    json body = {{"error", message}};
    return Response(s, body.dump());
}

}  // namespace

MagicLinkAuthController::MagicLinkAuthController() = default;
MagicLinkAuthController::~MagicLinkAuthController() = default;

// GET /api/m/<token> — the short form of a sign-in link (2026-10-24, so a
// reminder fits one SMS segment).  Forwards to the verify endpoint, which
// does everything (opens, previews, landing) exactly as for the long form.
Response MagicLinkAuthController::handleShort(const Request& request) {
    const std::string path = request.getPath();
    const std::string token = path.substr(path.find_last_of('/') + 1);
    const bool ok = token.size() >= 8 && token.size() <= 64 &&
        std::all_of(token.begin(), token.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_'; });
    if (!ok) return htmlError(HttpStatus::BAD_REQUEST, "That link is not complete — open the newest text instead.");
    Response r(HttpStatus::FOUND);
    r.setHeader("Location", publicBaseUrl() + "/api/auth/magic-link/verify?token=" + token);
    r.setHeader("Cache-Control", "no-store");
    r.setBody("Redirecting...");
    r.setHeader("Content-Type", "text/plain; charset=utf-8");
    return r;
}

void MagicLinkAuthController::registerRoutes(Router& router, const std::string& prefix) {
    router.post(prefix + "/magic-link/mint",   [this](const Request& r) { return handleMint(r); });
    router.get (prefix + "/magic-link/verify", [this](const Request& r) { return handleVerify(r); });
    router.get (prefix + "/me",                [this](const Request& r) { return handleMe(r); });
    router.post(prefix + "/logout",            [this](const Request& r) { return handleLogout(r); });
}

bool MagicLinkAuthController::useSecureCookies() const {
    // Node's check is `!/^http:\/\//i.test(PUBLIC_BASE_URL)` — i.e.
    // anything that's NOT plain HTTP gets the Secure flag.  We keep
    // identical semantics so cookies issued by either backend behave
    // the same way for the browser.
    const std::string& base = publicBaseUrl();
    if (base.size() < 7) return true;
    const std::string scheme = toLower(base.substr(0, 7));
    return scheme != "http://";
}

Response MagicLinkAuthController::handleMint(const Request& request) {
    // Signature-verified bearer via Controller::requireBearer. The
    // pre-2026-09-07 gate only base64-decoded the JWT payload, so a
    // hand-written {"userId":"1"} header was enough to mint a sign-in
    // link for ANY person_id.
    if (!requireBearer(request)) {
        return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
    }
    const long long callerUserId = bearerUserId(request);
    if (callerUserId <= 0) {
        return jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
    }
    const std::string adminUserIdStr = std::to_string(callerUserId);

    // A minted token IS a credential for person_id, so only club/super
    // admins and active coaches may create one. The #my per-row RSVP
    // reminder falls back to a plain footballhome.org link on 403, so a
    // player nudging a teammate never ends up holding their sign-in.
    if (!callerMayMint(callerUserId)) {
        return jsonError(HttpStatus::FORBIDDEN,
                         "Only club admins and coaches can send sign-in links");
    }

    json body;
    try {
        body = request.getBody().empty() ? json::object() : json::parse(request.getBody());
    } catch (const std::exception& e) {
        return jsonError(HttpStatus::BAD_REQUEST, std::string("Invalid JSON: ") + e.what());
    }

    auto personIdOpt = jsonInt(body, "person_id");
    if (!personIdOpt) return jsonError(HttpStatus::BAD_REQUEST, "person_id required");
    const long long personId = *personIdOpt;

    auto chatEventIdOpt = jsonInt(body, "chat_event_id");
    auto matchIdOpt     = jsonInt(body, "match_id");
    auto teamIdOpt      = jsonInt(body, "team_id");

    const std::string channel = toLower(trim(jsonStr(body, "channel")));
    const std::string contact = trim(jsonStr(body, "contact"));
    if (channel != "email" && channel != "sms") {
        return jsonError(HttpStatus::BAD_REQUEST, "channel must be 'email' or 'sms'");
    }
    if (contact.empty()) {
        return jsonError(HttpStatus::BAD_REQUEST, "contact required");
    }

    auto* db = Database::getInstance();

    try {
        // Resolve chat_event_id from (match_id, team_id) — picks the
        // most recently created chat_event for that match scoped to
        // the team's chat.  Mirrors the Node fallback verbatim.
        if (!chatEventIdOpt && matchIdOpt && teamIdOpt) {
            auto ev = db->query(
                "SELECT ce.id FROM chat_events ce "
                "JOIN chats c ON c.id = ce.chat_id "
                "WHERE ce.match_id = $1::int AND c.team_id = $2::int "
                "ORDER BY ce.id DESC LIMIT 1",
                {std::to_string(*matchIdOpt), std::to_string(*teamIdOpt)});
            if (!ev.empty()) chatEventIdOpt = ev[0]["id"].as<long long>();
        }

        // Resolve admin user (audit only; non-fatal if missing).
        std::string adminUserParam;
        try {
            auto admin = db->query(
                "SELECT id FROM users WHERE id = $1::int LIMIT 1",
                {adminUserIdStr});
            if (!admin.empty()) adminUserParam = admin[0]["id"].as<std::string>();
        } catch (...) {
            // Non-fatal — leave adminUserParam empty so we insert NULL.
        }

        // Fetch person.
        auto personRow = db->query(
            "SELECT id, first_name FROM persons WHERE id = $1::int LIMIT 1",
            {std::to_string(personId)});
        if (personRow.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "Person not found");
        }
        const std::string firstName = personRow[0]["first_name"].as<std::string>();

        // Fetch event (optional).  We let Postgres format the "when"
        // string in America/New_York so we don't have to drag a tz
        // database into the C++ side — exact same shape as the Node
        // toLocaleString output ("Sat, Jul 5 · 6:00 PM").
        std::string eventTitle;
        std::string eventLocation;
        std::string eventWhen;
        bool hasEvent = false;
        if (chatEventIdOpt) {
            auto evRow = db->query(
                "SELECT id, title, location, "
                "       to_char( "
                "         COALESCE(start_at, (event_date::timestamp + event_time))::timestamptz "
                "           AT TIME ZONE 'America/New_York', "
                "         'Dy, Mon FMDD\" \u00b7 \"FMHH12:MI AM') AS when_str "
                "  FROM chat_events WHERE id = $1::int LIMIT 1",
                {std::to_string(*chatEventIdOpt)});
            if (evRow.empty()) {
                return jsonError(HttpStatus::NOT_FOUND, "chat_event not found");
            }
            hasEvent = true;
            eventTitle    = evRow[0]["title"].is_null() ? std::string{} : evRow[0]["title"].as<std::string>();
            eventLocation = evRow[0]["location"].is_null() ? std::string{} : evRow[0]["location"].as<std::string>();
            eventWhen     = evRow[0]["when_str"].is_null() ? std::string{} : evRow[0]["when_str"].as<std::string>();
        }

        // Mint the token + write the row — shared with the roster WELCOME
        // button via MagicLinkService (2026-09-06), so every FH link a
        // coach sends is minted the same way.
        long long adminUserNum = 0;
        try { if (!adminUserParam.empty()) adminUserNum = std::stoll(adminUserParam); } catch (...) {}
        const auto minted = MagicLinkService::mint(
            personId, channel, contact, adminUserNum,
            chatEventIdOpt ? *chatEventIdOpt : 0);
        const std::string expiresIso = minted.expiresIso;
        const std::string verifyUrl  = minted.url;

        // ── Copy ── message_templates kind 'magic_link' / 'magic_link_sms',
        // tier 'event' (RSVP for one event) or 'invite' (the schedule
        // page) — migration 366.  Nothing is worded here.
        const bool forEvent = hasEvent && !eventTitle.empty();
        std::string whenWhere = eventWhen;
        if (!eventLocation.empty()) whenWhere += (whenWhere.empty() ? "" : ", ") + eventLocation;
        MessageCopy copy;
        const MessageCopy::Tokens tokens = {
            {"first", firstName}, {"event", eventTitle}, {"when", eventWhen},
            {"where", eventLocation}, {"when_where", whenWhere}, {"link", verifyUrl},
        };
        const std::string tier = forEvent ? "event" : "invite";
        const auto email = copy.render("magic_link", tier, tokens);
        const auto sms   = copy.render("magic_link_sms", tier, tokens);
        if (!email.ok() || !sms.ok())
            return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "magic_link template missing (migration 366)");

        json out = {
            {"url",               verifyUrl},
            {"expires_at",        expiresIso},
            {"person_first_name", firstName},
            {"event_title",       forEvent ? json(eventTitle) : json(nullptr)},
            {"event_when",        hasEvent && !eventWhen.empty()  ? json(eventWhen)  : json(nullptr)},
        };
        copy.addComposeHrefs(out, channel, contact, email.subject, email.body, sms.body);

        Response r(HttpStatus::OK, out.dump());
        r.setHeader("Content-Type", "application/json; charset=utf-8");
        return r;
    } catch (const std::exception& e) {
        std::cerr << "[POST /api/auth/magic-link/mint] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response MagicLinkAuthController::handleVerify(const Request& request) {
    const std::string token = request.getQueryParam("token");
    if (token.empty()) return htmlError(HttpStatus::BAD_REQUEST, "Missing token");

    auto* db = Database::getInstance();
    const std::string hash = fh::crypto::sha256Hex(token);

    try {
        auto row = db->query(
            "SELECT id, person_id, chat_event_id, match_id, COALESCE(landing, '') AS landing, "
            "       (expires_at < NOW()) AS expired "
            "  FROM magic_link_tokens WHERE token_hash = $1",
            {hash});
        if (row.empty()) {
            return htmlError(HttpStatus::NOT_FOUND, "Invalid or expired link");
        }
        if (row[0]["expired"].as<bool>()) {
            return htmlError(HttpStatus(410),
                "This link has expired \u2014 ask Jim to send you a new one.");
        }

        const long long tokenRowId = row[0]["id"].as<long long>();
        const long long personId   = row[0]["person_id"].as<long long>();
        const bool      hasEvent   = !row[0]["chat_event_id"].is_null();
        const long long chatEventId = hasEvent ? row[0]["chat_event_id"].as<long long>() : 0;
        // mig 544: a token minted for the live roll call card lands there
        // (rc/<slug>), signed in, the JWT in the query for the page to keep.
        const std::string landing  = row[0]["landing"].c_str();

        const std::string ua  = request.getHeader("User-Agent");
        const std::string xff = request.getHeader("X-Forwarded-For");
        const std::string ip  = firstForwardedIp(xff);

        // Every hit is an open on record (mig 647) — a messaging app's
        // link preview is flagged so it never reads as the person tapping.
        db->query("INSERT INTO magic_link_opens (token_id, user_agent, is_preview) "
                  "VALUES ($1::int, NULLIF($2, ''), fh_is_link_preview(NULLIF($2, '')))",
                  {std::to_string(tokenRowId), ua});

        auto& sessions = SessionService::getInstance();
        auto minted    = sessions.createSession(personId, ua, ip);

        db->query(
            "UPDATE magic_link_tokens "
            "   SET consumed_at = NOW(), consumed_session_id = $2::uuid "
            " WHERE id = $1::int",
            {std::to_string(tokenRowId), minted.sessionId});

        // Land the recipient on the CalendarScreen — the canonical RSVP
        // surface post-gcal (2026-07-17).  The legacy /#rsvp/ screen was
        // deleted with the pickup-RSVP rip; magic links generated
        // pre-rip that still carry a chat_event_id also land on
        // /#calendar (harmless \u2014 the recipient sees the event there
        // instead of a per-chat popup).
        // A link sent about one game (the squad game reminder, mig 384)
        // lands on that game's lineup instead.
        // Hand the SPA a JWT the way Google sign-in does (2026-09-23, a
        // parent: "that link does not lead me anywhere").  The session
        // cookie alone is invisible to app.js, which boots to the login
        // screen unless localStorage holds a token — so on a fresh phone
        // every magic link ended on the login page (the open item from the
        // squad reminder, mig 384).  A users row is attached when the
        // person has none (no password, like OAuth accounts, migration
        // 095); the JWT payload is byte-for-byte the shape
        // AuthController/OAuthController::generateJWT mint, and the landing
        // is /oauth-success?token=… which stores it, loads /api/auth/me
        // and continues to role-selection → #my (player-only auto-skip).
        // The cookie still rides along for the endpoints that read it.
        std::string userId;
        try {
            auto u = db->query("SELECT id FROM users WHERE person_id = $1::int ORDER BY id LIMIT 1",
                               {std::to_string(personId)});
            if (!u.empty()) {
                userId = u[0]["id"].c_str();
                // A row made only for admin view-as becomes their real login (mig 5418).
                db->query("UPDATE users SET view_as_only = false WHERE id = $1::int AND view_as_only", {userId});
            } else {
                auto ins = db->query("INSERT INTO users (person_id, is_active) VALUES ($1::int, true) RETURNING id",
                                     {std::to_string(personId)});
                if (!ins.empty()) userId = ins[0]["id"].c_str();
            }
        } catch (const std::exception& e) {
            std::cerr << "[magic-link] users row lookup failed for person " << personId << ": " << e.what() << std::endl;
        }
        // Every link lands on #my (owner 2026-09-23: "my page for all") —
        // the game a squad reminder is about is one tap away there.
        // landing "event/<id>/<pill>" (attendance-call texts, mig 1277) opens
        // that event's page instead of #my.
        const bool eventLanding = !landing.empty() && landing.find("..") == std::string::npos
                               && landing.rfind("event/", 0) == 0
                               && landing.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789/-") == std::string::npos;
        const std::string hashTarget = eventLanding ? "#" + landing : "#my";
        std::string target = publicBaseUrl() + "/" + hashTarget;
        if (!userId.empty()) {
            std::string email;
            try {
                auto em = db->query("SELECT email FROM person_emails WHERE person_id = $1::int ORDER BY is_primary DESC, id LIMIT 1",
                                    {std::to_string(personId)});
                if (!em.empty() && !em[0]["email"].is_null()) email = em[0]["email"].c_str();
            } catch (const std::exception&) {}
            const std::time_t now = std::time(nullptr);
            const std::time_t exp = now + (90LL * 24 * 60 * 60);  // 90 days, as the other two issuers
            std::ostringstream payload;
            payload << "{"
                    << "\"userId\":\"" << userId << "\","
                    << "\"email\":\""  << email  << "\","
                    << "\"role\":\"\","
                    << "\"iat\":" << now << ","
                    << "\"exp\":" << exp
                    << "}";
            // A base64url JWT is URL-safe as-is; no encoding needed.
            target = publicBaseUrl() + "/oauth-success?token=" + fh::crypto::signJwtHS256(payload.str()) + hashTarget;
            if (!landing.empty() && landing.find("..") == std::string::npos && landing.rfind("rc/", 0) == 0)
                target = publicBaseUrl() + "/" + landing + (landing.find('?') == std::string::npos ? "?token=" : "&token=")
                       + fh::crypto::signJwtHS256(payload.str());
        }
        (void)hasEvent;
        (void)chatEventId;

        Response r(HttpStatus::FOUND);
        r.setHeader("Location",   target);
        r.setHeader("Set-Cookie",
                    sessions.buildSetCookie(minted.cookieValue,
                                            SessionService::kSessionTtl,
                                            useSecureCookies()));
        // Browsers don't strictly need a body for 302 but some
        // intermediaries log warnings without one.
        r.setBody("Redirecting...");
        r.setHeader("Content-Type", "text/plain; charset=utf-8");
        return r;
    } catch (const std::exception& e) {
        std::cerr << "[GET /api/auth/magic-link/verify] " << e.what() << std::endl;
        return htmlError(HttpStatus::INTERNAL_SERVER_ERROR, "Sign-in failed");
    }
}

Response MagicLinkAuthController::handleMe(const Request& request) {
    // SECURITY: Bearer JWT wins over cookie when both are present — see
    // MyController::requireSession comment for the full rationale.  The
    // pre-2026-07-06 order (cookie first) allowed a stale magic-link
    // cookie for user B to override a freshly-minted OAuth JWT for user
    // A on shared devices, silently returning B's identity + data.
    const std::string authHeader = request.getHeader("Authorization");
    if (authHeader.size() > 7 && authHeader.compare(0, 7, "Bearer ") == 0) {
        const std::string token = authHeader.substr(7);
        std::string payloadJson;
        if (fh::crypto::verifyJwtHS256(token, &payloadJson)) {
            try {
                json payload = json::parse(payloadJson);
                auto userIdOpt = jsonInt(payload, "userId");
                if (userIdOpt) {
                    auto* db = Database::getInstance();
                    auto row = db->query(
                        "SELECT u.id AS user_id, p.id AS person_id, "
                        "       p.first_name, p.last_name, "
                        "       COALESCE(pe.email, '') AS email, "
                        "       COALESCE(al.name, '') AS admin_level "
                        "  FROM users u "
                        "  JOIN persons p ON p.id = u.person_id "
                        "  LEFT JOIN LATERAL ("
                        "    SELECT email FROM person_emails "
                        "     WHERE person_id = u.person_id "
                        "     ORDER BY is_primary DESC, id ASC LIMIT 1"
                        "  ) pe ON true "
                        "  LEFT JOIN admins a ON a.user_id = u.id "
                        "  LEFT JOIN admin_levels al ON al.id = a.admin_level_id "
                        " WHERE u.id = $1::int LIMIT 1",
                        {std::to_string(*userIdOpt)});
                    if (row.empty()) {
                        return jsonError(HttpStatus::NOT_FOUND, "User not found");
                    }
                    const std::string first = row[0]["first_name"].is_null() ? "" : row[0]["first_name"].as<std::string>();
                    const std::string last  = row[0]["last_name"].is_null()  ? "" : row[0]["last_name"].as<std::string>();
                    const std::string adminLevel = row[0]["admin_level"].is_null() ? "" : row[0]["admin_level"].as<std::string>();
                    std::string full = first;
                    if (!last.empty()) { if (!full.empty()) full += " "; full += last; }
                    json user = {
                        {"id",         row[0]["user_id"].as<std::string>()},
                        {"email",      row[0]["email"].as<std::string>()},
                        {"first_name", first},
                        {"last_name",  last},
                        {"name",       full},
                        {"role",       adminLevel},
                    };
                    json out = {
                        {"success", true},
                        {"message", "Current user retrieved successfully"},
                        {"data",    {{"user", user}}},
                    };
                    Response r(HttpStatus::OK, out.dump());
                    r.setHeader("Content-Type", "application/json; charset=utf-8");
                    // Defense in depth: also clear any stale fh_sess
                    // cookie hitting this endpoint, so subsequent calls
                    // don't get silently re-attached to the wrong user.
                    r.setHeader("Set-Cookie",
                                "fh_sess=; Path=/; Max-Age=0; SameSite=Lax; HttpOnly");
                    return r;
                }
            } catch (const std::exception& e) {
                std::cerr << "[GET /api/auth/me] Bearer fallback: " << e.what() << std::endl;
                // fall through to cookie path
            }
        }
    }

    const std::string cookie  = request.getHeader("Cookie");
    const std::string sessVal = SessionService::parseCookieValue(cookie, SessionService::kCookieName);
    auto resolved = SessionService::getInstance().requireSession(sessVal);

    if (!resolved) {
        return jsonError(HttpStatus::UNAUTHORIZED,
                         sessVal.empty() ? "Not signed in" : "Session expired");
    }

    auto* db = Database::getInstance();
    try {
        auto row = db->query(
            "SELECT id, first_name, last_name, birth_date::text AS birth_date "
            "  FROM persons WHERE id = $1::int LIMIT 1",
            {std::to_string(resolved->personId)});
        if (row.empty()) {
            return jsonError(HttpStatus::NOT_FOUND, "Person not found");
        }
        json person = {
            {"id",         row[0]["id"].as<long long>()},
            {"first_name", row[0]["first_name"].as<std::string>()},
            {"last_name",  row[0]["last_name"].as<std::string>()},
            {"birth_date", row[0]["birth_date"].is_null()
                              ? json(nullptr)
                              : json(row[0]["birth_date"].as<std::string>())},
        };
        json out = {{"person", person}, {"sessionId", resolved->sessionId}};
        Response r(HttpStatus::OK, out.dump());
        r.setHeader("Content-Type", "application/json; charset=utf-8");
        return r;
    } catch (const std::exception& e) {
        std::cerr << "[GET /api/auth/me] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, e.what());
    }
}

Response MagicLinkAuthController::handleLogout(const Request& request) {
    const std::string cookie  = request.getHeader("Cookie");
    const std::string sessVal = SessionService::parseCookieValue(cookie, SessionService::kCookieName);
    auto resolved = SessionService::getInstance().requireSession(sessVal);
    if (!resolved) {
        return jsonError(HttpStatus::UNAUTHORIZED,
                         sessVal.empty() ? "Not signed in" : "Session expired");
    }
    SessionService::getInstance().revoke(resolved->sessionId);

    json out = {{"ok", true}};
    Response r(HttpStatus::OK, out.dump());
    r.setHeader("Content-Type", "application/json; charset=utf-8");
    r.setHeader("Set-Cookie",
                SessionService::getInstance().buildClearCookie(useSecureCookies()));
    return r;
}
