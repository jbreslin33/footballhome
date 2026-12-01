#include "Controller.h"
#include "Crypto.h"
#include "../database/Database.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <future>
#include <sstream>
#include <regex>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

Response Controller::jsonResponse(const std::string& json) {
    return Response::json(json);
}

Response Controller::jsonResponse(HttpStatus status, const std::string& json) {
    Response response(status);
    response.setJson(json);
    return response;
}

Response Controller::errorResponse(HttpStatus status, const std::string& message) {
    std::ostringstream json;
    json << "{\"success\":false,\"error\":\"" << message << "\"}";
    return jsonResponse(status, json.str());
}

Response Controller::successResponse(const std::string& message) {
    std::ostringstream json;
    json << "{\"success\":true,\"message\":\"" << message << "\"}";
    return jsonResponse(json.str());
}

bool Controller::validateJsonRequest(const Request& request, Response& error_response) {
    if (!request.isJson()) {
        error_response = errorResponse(HttpStatus::BAD_REQUEST, "Content-Type must be application/json");
        return false;
    }
    
    if (request.getBody().empty()) {
        error_response = errorResponse(HttpStatus::BAD_REQUEST, "Request body is required");
        return false;
    }
    
    return true;
}

std::string Controller::extractJsonField(const std::string& json, const std::string& field) {
    // Simple JSON field extraction using regex
    // For production use, consider a proper JSON library like nlohmann/json
    
    // Try string value first: "field": "value"
    std::string strPattern = "\"" + field + "\"\\s*:\\s*\"([^\"]+)\"";
    std::regex str_regex(strPattern);
    std::smatch match;
    
    if (std::regex_search(json, match, str_regex)) {
        std::string raw = match[1].str();
        // Unescape JSON escape sequences
        std::string result;
        result.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); i++) {
            if (raw[i] == '\\' && i + 1 < raw.size()) {
                switch (raw[i + 1]) {
                    case 'n':  result += '\n'; i++; break;
                    case 'r':  result += '\r'; i++; break;
                    case 't':  result += '\t'; i++; break;
                    case '\\': result += '\\'; i++; break;
                    case '"':  result += '"';  i++; break;
                    case '/':  result += '/';  i++; break;
                    default:   result += raw[i]; break;
                }
            } else {
                result += raw[i];
            }
        }
        return result;
    }
    
    // Try numeric/bool/null value: "field": 123 or "field": true
    std::string numPattern = "\"" + field + "\"\\s*:\\s*([^,}\\s]+)";
    std::regex num_regex(numPattern);
    
    if (std::regex_search(json, match, num_regex)) {
        std::string val = match[1].str();
        if (val != "null") return val;
    }
    
    return "";
}

std::string Controller::getPathParam(const Request& request, const std::string& param_name) {
    // This is a placeholder for path parameter extraction
    // Would need to be implemented with proper route matching
    // For now, return empty string
    return "";
}

// ────────────────────────────────────────────────────────────────────────────
// Shared helpers (previously duplicated in 8+ controllers).
// ────────────────────────────────────────────────────────────────────────────

std::string Controller::createJSONResponse(bool success,
                                           const std::string& message,
                                           const std::string& data) {
    std::ostringstream out;
    out << "{\"success\":" << (success ? "true" : "false")
        << ",\"message\":\"" << escapeJson(message) << "\"";
    if (!data.empty()) {
        out << ",\"data\":" << data;
    }
    out << "}";
    return out.str();
}

std::string Controller::escapeJson(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char c : input) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                // Cast to unsigned char so UTF-8 multi-byte sequences (high bytes
                // 0x80-0xFF) are passed through unchanged.  Using signed `char`
                // would treat them as negative and incorrectly escape them as
                // control characters, mangling emoji and non-ASCII text.
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x",
                                  static_cast<unsigned int>(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    return out;
}

bool Controller::requireBearer(const Request& request) {
    std::string h = request.getHeader("Authorization");
    if (h.empty()) h = request.getHeader("authorization");
    if (h.size() <= 7 || h.compare(0, 7, "Bearer ") != 0) return false;

    // Verify signature + exp against the process JWT secret.  This is the
    // ONLY authentication gate on the server — no route may skip it.  If
    // this returns false the token is malformed, forged, has the wrong
    // alg, or has expired; the handler will emit a 401 without leaking
    // which of those failed.
    const std::string token = h.substr(7);
    std::string payload;
    if (!fh::crypto::verifyJwtHS256(token, &payload)) return false;

    // ── Activity heartbeat ────────────────────────────────────────
    // On every successfully-authenticated request bump users.last_seen_at
    // so club admins can spot dormant accounts on the Members screen.
    // Rules:
    //   • Skip when `?asPersonId=` is set — that's an admin view-as
    //     session; falsifying either the admin's OR the target's
    //     activity would corrupt the dormancy ledger.  (See
    //     MyController::applyImpersonation.)
    //   • Throttle to once per minute per user via the WHERE clause so
    //     a page burst doesn't hammer the DB.
    //   • Fire-and-forget: never let a bump failure break auth.  If the
    //     column is missing (pre-migration) or the query throws we
    //     swallow it and continue — the request has already been
    //     authenticated by the JWT check above.
    if (request.getQueryParam("asPersonId").empty() && request.getHeader("X-FH-View-As-Active").empty()) {
        // Pull "userId":"NNN" from the JWT payload.  Payload is minted by
        // AuthController::generateJWT / OAuthController::generateJWT in a
        // byte-compatible shape — quoted string, not a bare integer.
        static const std::regex uidRe("\"userId\"\\s*:\\s*\"([0-9]+)\"");
        std::smatch m;
        if (std::regex_search(payload, m, uidRe) && m.size() > 1) {
            try {
                auto* db = Database::getInstance();
                std::vector<std::string> params;
                params.push_back(m[1].str());
                db->query(
                    "UPDATE users SET last_seen_at = NOW() "
                    " WHERE id = $1::int "
                    "   AND (last_seen_at IS NULL "
                    "        OR last_seen_at < NOW() - INTERVAL '1 minute')",
                    params);
            } catch (const std::exception& e) {
                // Log once and move on — auth already succeeded.
                std::cerr << "[requireBearer] last_seen_at bump failed: "
                          << e.what() << std::endl;
            }
        }
    }

    return true;
}

long long Controller::bearerUserId(const Request& request) {
    std::string h = request.getHeader("Authorization");
    if (h.empty()) h = request.getHeader("authorization");
    if (h.size() <= 7 || h.compare(0, 7, "Bearer ") != 0) return 0;
    const std::string token = h.substr(7);
    std::string payload;
    if (!fh::crypto::verifyJwtHS256(token, &payload)) return 0;
    static const std::regex uidRe("\"userId\"\\s*:\\s*\"([0-9]+)\"");
    std::smatch m;
    if (!std::regex_search(payload, m, uidRe) || m.size() < 2) return 0;
    try { return std::stoll(m[1].str()); } catch (...) { return 0; }
}

bool Controller::requireAdminLevel(const Request& request,
                                    const std::vector<std::string>& allowedLevels) {
    std::string h = request.getHeader("Authorization");
    if (h.empty()) h = request.getHeader("authorization");
    if (h.size() <= 7 || h.compare(0, 7, "Bearer ") != 0) return false;

    const std::string token = h.substr(7);
    std::string payload;
    if (!fh::crypto::verifyJwtHS256(token, &payload)) return false;

    static const std::regex uidRe("\"userId\"\\s*:\\s*\"([0-9]+)\"");
    std::smatch m;
    if (!std::regex_search(payload, m, uidRe) || m.size() <= 1) return false;

    try {
        auto* db = Database::getInstance();
        pqxx::result result = db->query(
            "SELECT al.name FROM admins a "
            "JOIN admin_levels al ON al.id = a.admin_level_id "
            "WHERE a.user_id = $1::int",
            {m[1].str()});
        if (result.empty()) return false;
        const std::string level = result[0][0].as<std::string>();
        return std::find(allowedLevels.begin(), allowedLevels.end(), level) != allowedLevels.end();
    } catch (const std::exception& e) {
        std::cerr << "[requireAdminLevel] lookup failed: " << e.what() << std::endl;
        return false;
    }
}

HttpStatus Controller::denialStatus(const Request& request) {
    return bearerUserId(request) ? HttpStatus::FORBIDDEN : HttpStatus::UNAUTHORIZED;
}

bool Controller::canManageTeam(const Request& request, int teamId) {
    std::string h = request.getHeader("Authorization");
    if (h.empty()) h = request.getHeader("authorization");
    if (h.size() <= 7 || h.compare(0, 7, "Bearer ") != 0) return false;

    const std::string token = h.substr(7);
    std::string payload;
    if (!fh::crypto::verifyJwtHS256(token, &payload)) return false;

    static const std::regex uidRe("\"userId\"\\s*:\\s*\"([0-9]+)\"");
    std::smatch m;
    if (!std::regex_search(payload, m, uidRe) || m.size() <= 1) return false;
    const std::string userId = m[1].str();

    try {
        auto* db = Database::getInstance();

        // Full club-admin bypass — same levels requireAdminLevel treats as
        // club-management-capable elsewhere (People/Billing/RSVP-eligibility).
        pqxx::result adminResult = db->query(
            "SELECT al.name FROM admins a "
            "JOIN admin_levels al ON al.id = a.admin_level_id "
            "WHERE a.user_id = $1::int",
            {userId});
        if (!adminResult.empty()) {
            const std::string level = adminResult[0][0].as<std::string>();
            if (level == "club" || level == "super") return true;
        }

        // Otherwise: must specifically coach this team.
        pqxx::result coachResult = db->query(
            "SELECT 1 FROM team_coaches tc "
            "JOIN coaches co ON co.id = tc.coach_id "
            "JOIN users u ON u.person_id = co.person_id "
            "WHERE u.id = $1::int AND tc.team_id = $2::int",
            {userId, std::to_string(teamId)});
        return !coachResult.empty();
    } catch (const std::exception& e) {
        std::cerr << "[canManageTeam] lookup failed: " << e.what() << std::endl;
        return false;
    }
}
// ────────────────────────────────────────────────────────────────────────────
// LA-sync route primitives.  See doc block in Controller.h.
//
// Pattern:  every la<Verb>(router, path, programs, handler) call registers
// a route whose dispatch is:
//   1. Run LaProgramSync::run() for each programId in `programs` — in
//      PARALLEL when there is more than one (std::async).  Since 12/01
//      laGet takes the kept result (LaCache below) and refreshes it in the
//      background when stale; writes still sync live.
//   2. Aggregate results into an LaSyncMap keyed by programId.  Programs
//      whose sync threw are absent from the map (already logged); the
//      handler decides whether to serve stale DB state or 5xx.
//   3. Invoke handler(req, syncMap).
//
// Handlers must never fetch LA directly — the whole point is that this
// wrapper is the only path.  scripts/enforce-la-sync.sh flags handlers
// that read person_la_memberships without going through a la* wrapper.
// ────────────────────────────────────────────────────────────────────────────


// ── LaCache — the last LA sync result per program (owner 12/01) ────────────
namespace {

constexpr int kLaFreshSeconds = 60;   // a result younger than this is used as-is

struct LaEntry {
    std::shared_ptr<const LaProgramSync::Result> result;   // last good sync
    std::chrono::steady_clock::time_point attemptedAt{};    // last try, good or bad
    std::chrono::system_clock::time_point syncedAt{};       // last good sync (wall clock)
    bool        running = false;
    bool        lastFailed = false;
    std::string lastError;
    size_t      fingerprint = 0;
    unsigned long long gen = 0;      // +1 every finished attempt
    unsigned long long changes = 0;  // +1 when a sync changed what pages show
};

std::mutex& laMu() { static std::mutex m; return m; }
std::condition_variable& laCv() { static std::condition_variable c; return c; }
std::unordered_map<int, LaEntry>& laMap() { static std::unordered_map<int, LaEntry> m; return m; }

// What a page shows from a sync: who is active, statuses, LA payment state.
size_t laFingerprint(const LaProgramSync::Result& r) {
    std::ostringstream o;
    for (const auto& u : r.activeUserIds) o << u << ',';
    o << '|';
    std::map<std::string, std::string> st(r.statusByUser.begin(), r.statusByUser.end());
    for (const auto& [u, v] : st) o << u << '=' << v << ',';
    o << '|';
    std::map<long long, LaProgramSync::LaPayment> pay(r.paymentByRegistration.begin(), r.paymentByRegistration.end());
    for (const auto& [id, p] : pay) o << id << ':' << p.amountPaid << '/' << p.totalDue << '/' << p.outstanding << '/' << p.paymentStatus << ',';
    return std::hash<std::string>{}(o.str());
}

// Record a finished attempt.  Caller does NOT hold laMu().  `owner` = the
// attempt that set running (a live write-path sync is not, and must not
// end a background refresh still out).
void laStore(int pid, const LaProgramSync::Result* r, const std::string& error, bool owner = true) {
    std::lock_guard<std::mutex> lk(laMu());
    auto& e = laMap()[pid];
    if (owner) e.running = false;
    e.attemptedAt = std::chrono::steady_clock::now();
    ++e.gen;
    if (r) {
        const size_t fp = laFingerprint(*r);
        if (e.result && fp != e.fingerprint) ++e.changes;
        e.fingerprint = fp;
        e.result = std::make_shared<const LaProgramSync::Result>(*r);
        e.syncedAt = std::chrono::system_clock::now();
        e.lastFailed = false;
        e.lastError.clear();
    } else {
        e.lastFailed = true;
        e.lastError = error;
    }
    laCv().notify_all();
}

// One attempt for a program the caller has marked running.  Never throws.
void laRunOne(int pid) {
    try {
        LaProgramSync sync;
        auto r = sync.run(pid);
        laStore(pid, &r, "");
    } catch (const std::exception& ex) {
        std::cerr << "[laSync program=" << pid << "] failed: " << ex.what() << std::endl;
        laStore(pid, nullptr, ex.what());
    } catch (...) {
        laStore(pid, nullptr, "unknown error");
    }
}

std::string laIso(std::chrono::system_clock::time_point tp) {
    if (tp == std::chrono::system_clock::time_point::max() || !tp.time_since_epoch().count()) return "";
    const std::time_t t = std::chrono::system_clock::to_time_t(tp);
    char buf[32]; std::tm tm{}; gmtime_r(&t, &tm);
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

std::string laJsonEsc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (static_cast<unsigned char>(c) < 0x20) o += ' ';
        else o += c;
    }
    return o;
}

} // namespace

Controller::LaSyncMap Controller::syncProgramsCached(const std::vector<int>& programs, LaSyncInfo* info) {
    LaSyncMap out;
    if (programs.empty()) return out;
    const auto now = std::chrono::steady_clock::now();
    std::vector<int> coldOwned, coldWait, warmKick;
    {
        std::lock_guard<std::mutex> lk(laMu());
        for (int pid : programs) {
            auto& e = laMap()[pid];
            if (e.result) {
                out.emplace(pid, *e.result);
                const bool stale = now - e.attemptedAt >= std::chrono::seconds(kLaFreshSeconds);
                if (stale && !e.running) { e.running = true; warmKick.push_back(pid); }
                if (e.running && info) {
                    if (!info->refreshing.empty()) info->refreshing += ',';
                    info->refreshing += std::to_string(pid) + ':' + std::to_string(e.gen) + ':' + std::to_string(e.changes);
                }
            } else if (e.running) {
                coldWait.push_back(pid);
            } else {
                e.running = true;
                coldOwned.push_back(pid);
            }
        }
    }
    for (int pid : warmKick) std::thread([pid]() { laRunOne(pid); }).detach();

    // Cold programs (nothing kept yet): sync now, in parallel, like before.
    std::vector<std::future<void>> futures;
    for (int pid : coldOwned) futures.push_back(std::async(std::launch::async, [pid]() { laRunOne(pid); }));
    for (auto& f : futures) f.get();
    if (!coldOwned.empty() || !coldWait.empty()) {
        std::unique_lock<std::mutex> lk(laMu());
        laCv().wait_for(lk, std::chrono::seconds(90), [&]() {
            for (int pid : coldWait) if (laMap()[pid].running) return false;
            return true;
        });
        for (int pid : coldOwned) if (auto& e = laMap()[pid]; e.result) out.emplace(pid, *e.result);
        for (int pid : coldWait)  if (auto& e = laMap()[pid]; e.result) out.emplace(pid, *e.result);
    }
    if (info) {
        std::lock_guard<std::mutex> lk(laMu());
        auto oldest = std::chrono::system_clock::time_point::max();
        for (int pid : programs) {
            const auto& e = laMap()[pid];
            if (e.lastFailed && !e.running) info->failed = true;
            if (!e.result) info->failed = true;
            else if (e.syncedAt < oldest) oldest = e.syncedAt;
        }
        info->syncedAt = laIso(oldest);
    }
    return out;
}

// GET /api/la-sync/wait?t=pid:gen:changes,…  → waits (≤ timeoutSec) for
// those background refreshes, then answers
//   {"done":bool,"ok":bool,"changed":bool,"synced_at":"ISO","error":"…"}
// done=false = still running at the timeout (the page shows red).
std::string Controller::laSyncWaitJson(const std::string& token, int timeoutSec) {
    struct Want { int pid; unsigned long long gen, changes; };
    std::vector<Want> wants;
    std::stringstream ss(token);
    std::string part;
    while (std::getline(ss, part, ',')) {
        unsigned long long a = 0, b = 0, c = 0;
        if (std::sscanf(part.c_str(), "%llu:%llu:%llu", &a, &b, &c) == 3) wants.push_back({static_cast<int>(a), b, c});
    }
    if (wants.empty()) return "{\"done\":true,\"ok\":true,\"changed\":false}";
    std::unique_lock<std::mutex> lk(laMu());
    const bool done = laCv().wait_for(lk, std::chrono::seconds(timeoutSec), [&]() {
        for (const auto& w : wants) { const auto& e = laMap()[w.pid]; if (e.running || e.gen <= w.gen) return false; }
        return true;
    });
    bool ok = true, changed = false;
    std::string error;
    std::chrono::system_clock::time_point oldest = std::chrono::system_clock::time_point::max();
    for (const auto& w : wants) {
        const auto& e = laMap()[w.pid];
        if (e.changes != w.changes) changed = true;
        if (e.gen > w.gen && e.lastFailed) { ok = false; if (error.empty()) error = e.lastError; }
        if (e.syncedAt.time_since_epoch().count() && e.syncedAt < oldest) oldest = e.syncedAt;
    }
    const std::string iso = laIso(oldest);
    return std::string("{\"done\":") + (done ? "true" : "false")
         + ",\"ok\":" + (done && ok ? "true" : "false")
         + ",\"changed\":" + (changed ? "true" : "false")
         + ",\"synced_at\":\"" + iso + "\""
         + ",\"error\":\"" + laJsonEsc(error) + "\"}";
}

// Fill the cache for every program right after boot, so the first page
// after a deploy doesn't wait on LeagueApps.
void Controller::warmLaCache() {
    std::thread([]() {
        try { syncPrograms(allLaProgramIds()); }
        catch (const std::exception& e) { std::cerr << "[laSync warm] " << e.what() << std::endl; }
    }).detach();
}

Controller::LaSyncMap Controller::syncPrograms(const std::vector<int>& programs) {
    LaSyncMap out;
    if (programs.empty()) return out;

    // Single-program fast path skips thread setup / joining overhead —
    // by far the common case (rosters + payments per-tab endpoints).
    if (programs.size() == 1) {
        try {
            LaProgramSync sync;
            auto r = sync.run(programs[0]);
            laStore(programs[0], &r, "", false);
            out.emplace(programs[0], std::move(r));
        } catch (const std::exception& e) {
            std::cerr << "[laSync program=" << programs[0]
                      << "] failed: " << e.what() << std::endl;
        }
        return out;
    }

    // Multi-program fan-out.  A 4-program screen now takes MAX(single) not
    // SUM(all four) — payments-tabs are the biggest beneficiary.  We
    // std::launch::async so the runtime creates real threads (deferred
    // launch here would serialise the .get()s).
    std::vector<std::future<std::pair<int, LaProgramSync::Result>>> futures;
    futures.reserve(programs.size());
    for (int pid : programs) {
        futures.push_back(std::async(std::launch::async, [pid]() {
            LaProgramSync sync;
            auto r = sync.run(pid);
            laStore(pid, &r, "", false);
            return std::make_pair(pid, std::move(r));
        }));
    }
    for (auto& f : futures) {
        try {
            auto p = f.get();
            out.emplace(p.first, std::move(p.second));
        } catch (const std::exception& e) {
            std::cerr << "[laSync] parallel branch failed: "
                      << e.what() << std::endl;
        }
    }
    return out;
}

// Enumerate every LA program in the registry.  Used by dynamic-programs
// laGet() sites (profile page, admin backfill, cross-category rosters)
// that need to guarantee membership state is fresh across every category
// before rendering.  Order: active variant first (most common lookups),
// then everything else by program_id — deterministic so debug logs and
// timing traces line up run-to-run.
std::vector<int> Controller::allLaProgramIds() {
    std::vector<int> out;
    try {
        auto rows = Database::getInstance()->query(
            "SELECT program_id FROM leagueapps_programs "
            " WHERE program_id IS NOT NULL "
            " ORDER BY (variant = 'active') DESC, program_id");
        out.reserve(rows.size());
        for (const auto& r : rows) {
            if (!r["program_id"].is_null()) {
                out.push_back(r["program_id"].as<int>());
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[Controller::allLaProgramIds] enumerate failed: "
                  << e.what() << std::endl;
    }
    return out;
}

// Pickup-variant programs only.  Read from the registry rather than an
// env var or a hardcoded id so a category the club adds later is picked
// up without a code change (the same reason migration 298 moved league
// crests into the DB).
std::vector<int> Controller::laPickupProgramIds() {
    std::vector<int> out;
    try {
        auto rows = Database::getInstance()->query(
            "SELECT program_id FROM leagueapps_programs "
            " WHERE variant = 'pickup' AND program_id IS NOT NULL "
            " ORDER BY program_id");
        out.reserve(rows.size());
        for (const auto& r : rows) {
            if (!r["program_id"].is_null()) out.push_back(r["program_id"].as<int>());
        }
    } catch (const std::exception& e) {
        std::cerr << "[Controller::laPickupProgramIds] enumerate failed: "
                  << e.what() << std::endl;
    }
    return out;
}

// Wrap a router.<verb>() registration with an automatic LA sync before
// dispatch.  `programs` is captured by value so the handler always sees
// the exact list its author declared, even if the caller's local mutates.

void Controller::laGet(Router& router, const std::string& path,
                       std::vector<int> programs, LaHandler handler) {
    router.get(path, [programs = std::move(programs),
                      handler  = std::move(handler)](const Request& req) {
        LaSyncInfo info;
        auto sync = Controller::syncProgramsCached(programs, &info);
        Response res = handler(req, sync);
        if (!info.refreshing.empty()) res.setHeader("X-LA-Refreshing", info.refreshing);
        if (!info.syncedAt.empty())   res.setHeader("X-LA-Synced-At", info.syncedAt);
        if (info.failed)              res.setHeader("X-LA-Failed", "1");
        return res;
    });
}
void Controller::laPost(Router& router, const std::string& path,
                        std::vector<int> programs, LaHandler handler) {
    router.post(path, [programs = std::move(programs),
                       handler  = std::move(handler)](const Request& req) {
        auto sync = Controller::syncPrograms(programs);
        return handler(req, sync);
    });
}
void Controller::laPut(Router& router, const std::string& path,
                       std::vector<int> programs, LaHandler handler) {
    router.put(path, [programs = std::move(programs),
                      handler  = std::move(handler)](const Request& req) {
        auto sync = Controller::syncPrograms(programs);
        return handler(req, sync);
    });
}
void Controller::laDel(Router& router, const std::string& path,
                       std::vector<int> programs, LaHandler handler) {
    router.del(path, [programs = std::move(programs),
                      handler  = std::move(handler)](const Request& req) {
        auto sync = Controller::syncPrograms(programs);
        return handler(req, sync);
    });
}

// ── Dynamic-programs overloads (programs decided at request time) ──────────

void Controller::laGet(Router& router, const std::string& path,
                       LaProgramsForRequest programsForRequest, LaHandler handler) {
    router.get(path, [programsForRequest = std::move(programsForRequest),
                      handler            = std::move(handler)](const Request& req) {
        LaSyncInfo info;
        auto sync = Controller::syncProgramsCached(programsForRequest(req), &info);
        Response res = handler(req, sync);
        if (!info.refreshing.empty()) res.setHeader("X-LA-Refreshing", info.refreshing);
        if (!info.syncedAt.empty())   res.setHeader("X-LA-Synced-At", info.syncedAt);
        if (info.failed)              res.setHeader("X-LA-Failed", "1");
        return res;
    });
}
void Controller::laPost(Router& router, const std::string& path,
                        LaProgramsForRequest programsForRequest, LaHandler handler) {
    router.post(path, [programsForRequest = std::move(programsForRequest),
                       handler            = std::move(handler)](const Request& req) {
        auto sync = Controller::syncPrograms(programsForRequest(req));
        return handler(req, sync);
    });
}
void Controller::laPut(Router& router, const std::string& path,
                       LaProgramsForRequest programsForRequest, LaHandler handler) {
    router.put(path, [programsForRequest = std::move(programsForRequest),
                      handler            = std::move(handler)](const Request& req) {
        auto sync = Controller::syncPrograms(programsForRequest(req));
        return handler(req, sync);
    });
}
void Controller::laDel(Router& router, const std::string& path,
                       LaProgramsForRequest programsForRequest, LaHandler handler) {
    router.del(path, [programsForRequest = std::move(programsForRequest),
                      handler            = std::move(handler)](const Request& req) {
        auto sync = Controller::syncPrograms(programsForRequest(req));
        return handler(req, sync);
    });
}
