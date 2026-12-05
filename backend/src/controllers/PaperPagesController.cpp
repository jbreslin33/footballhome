#include "PaperPagesController.h"

#include <sys/stat.h>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <regex>

#include "PhoneRelayController.h"
#include "../database/Database.h"
#include "../third_party/json.hpp"

using nlohmann::json;

namespace {

// Host ./archive/newspapers-fullres (docker-compose backend volume) — outside
// frontend/, never served publicly.
const char* kArchive = "/app/archive/newspapers-fullres";

Response jsonOut(HttpStatus s, const json& body) {
    Response r(s, body.dump());
    r.setHeader("Content-Type", "application/json; charset=utf-8");
    return r;
}
Response jsonError(HttpStatus s, const std::string& message) { return jsonOut(s, {{"error", message}}); }

bool parseBody(const Request& request, json* body, Response* error) {
    try {
        *body = request.getBody().empty() ? json::object() : json::parse(request.getBody());
        if (!body->is_object()) throw std::runtime_error("expected an object");
        return true;
    } catch (const std::exception& e) {
        *error = jsonError(HttpStatus::BAD_REQUEST, std::string("Invalid JSON: ") + e.what());
        return false;
    }
}

std::string base64Decode(const std::string& in) {
    static int table[256];
    static bool init = false;
    if (!init) {
        for (int& v : table) v = -1;
        const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) table[static_cast<unsigned char>(a[i])] = i;
        init = true;
    }
    std::string out;
    out.reserve(in.size() * 3 / 4);
    int val = 0, bits = -8;
    for (unsigned char c : in) {
        if (c == '=') break;
        if (table[c] < 0) continue;
        val = (val << 6) + table[c];
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<char>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

// Spaces → _, anything else odd dropped: "The Philadelphia Inquirer" → The_Philadelphia_Inquirer.
std::string fileWord(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c))) out.push_back(c);
        else if (c == ' ' || c == '_' || c == '-') { if (!out.empty() && out.back() != '_') out.push_back('_'); }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

// The name Newspapers.com's own Save as JPG gives a page, from the viewer
// title "Apr 05, 1931, page 33 - The Philadelphia Inquirer"
// → The_Philadelphia_Inquirer_1931_04_05_Page_33.jpg (crop_pages.py key_from_file).
std::string nameFromTitle(const std::string& title) {
    static const std::regex re(R"(^(\w{3}) (\d{2}), (\d{4}), page (\S+) - (.+)$)");
    static const std::string months = "JanFebMarAprMayJunJulAugSepOctNovDec";
    std::smatch m;
    if (!std::regex_match(title, m, re)) return "";
    const auto at = months.find(m[1].str());
    if (at == std::string::npos || at % 3) return "";
    char mm[3];
    std::snprintf(mm, sizeof mm, "%02d", static_cast<int>(at / 3 + 1));
    const std::string paper = fileWord(m[5].str()), page = fileWord(m[4].str());
    if (paper.empty() || page.empty()) return "";
    return paper + "_" + m[3].str() + "_" + mm + "_" + m[2].str() + "_Page_" + page + ".jpg";
}

}  // namespace

void PaperPagesController::registerRoutes(Router& router, const std::string& prefix) {
    router.post(prefix + "/device/next", [this](const Request& r) { return handleNext(r); });
    router.post(prefix + "/device/save", [this](const Request& r) { return handleSave(r); });
    router.post(prefix + "/device/fail", [this](const Request& r) { return handleFail(r); });
    router.post(prefix + "/device/search-save", [this](const Request& r) { return handleSearchSave(r); });
    router.get(prefix + "/public/summary", [this](const Request& r) { return handlePublicSummary(r); });
}

bool PaperPagesController::requireAdminDevice(const Request& request, long long* deviceId, Response* error) {
    long long personId = 0;
    if (!PhoneRelayController::deviceFromRequest(request, deviceId, &personId)) {
        *error = jsonError(HttpStatus::UNAUTHORIZED, "This phone is not paired.");
        return false;
    }
    auto ok = Database::getInstance()->query(
        "SELECT 1 FROM users u JOIN admins a ON a.user_id = u.id JOIN admin_levels al ON al.id = a.admin_level_id "
        " WHERE u.person_id = $1::int AND al.name IN ('club', 'super') LIMIT 1", {std::to_string(personId)});
    if (ok.empty()) { *error = jsonError(HttpStatus::FORBIDDEN, "Newspaper pages are for club admins' phones."); return false; }
    return true;
}

// POST /device/next — claim the oldest queued page (claims lapse after
// claim_seconds, so a phone that dies mid-page doesn't strand it).
Response PaperPagesController::handleNext(const Request& request) {
    long long deviceId = 0;
    Response error(HttpStatus::OK, "");
    if (!requireAdminDevice(request, &deviceId, &error)) return error;
    try {
        auto* db = Database::getInstance();
        db->query("UPDATE phone_relay_devices SET last_seen_at = now() WHERE id = $1::int", {std::to_string(deviceId)});
        auto pol = db->query("SELECT is_on, gap_seconds, load_timeout_seconds, fail_pause_seconds, fails_before_pause, "
                             "       page_url_template, step_script, off_message, done_message, next_kind, "
                             "       search_url_template, search_script, search_gap_seconds, search_timeout_seconds, search_split_over "
                             "  FROM paper_fetch_policy WHERE id = 1");
        if (pol.empty()) return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "paper_fetch_policy missing");
        const auto& p = pol[0];
        json policy = {{"gap_seconds", p["gap_seconds"].as<int>()},
                       {"load_timeout_seconds", p["load_timeout_seconds"].as<int>()},
                       {"fail_pause_seconds", p["fail_pause_seconds"].as<int>()},
                       {"fails_before_pause", p["fails_before_pause"].as<int>()}};
        auto counts = db->query(
            "SELECT count(*) FILTER (WHERE status = 'queued') AS remaining, "
            "       count(*) FILTER (WHERE status = 'saved' AND saved_at > date_trunc('day', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York') AS today, "
            "       count(*) FILTER (WHERE status = 'saved') AS saved, count(*) FILTER (WHERE status = 'failed') AS failed "
            "  FROM paper_page_fetches f, paper_fetch_policy pp WHERE pp.id = 1 AND (f.status <> 'queued' OR f.priority <= pp.fetch_max_priority)");
        auto sc = db->query("SELECT count(*) FILTER (WHERE status = 'queued'), count(*) FILTER (WHERE status = 'done') FROM paper_searches");
        json out = {{"policy", policy},
                    {"searches_left", sc[0][0].as<long long>()},
                    {"searches_done", sc[0][1].as<long long>()},
                    {"remaining", counts[0]["remaining"].as<long long>()},
                    {"saved_today", counts[0]["today"].as<long long>()},
                    {"saved", counts[0]["saved"].as<long long>()},
                    {"failed", counts[0]["failed"].as<long long>()}};
        if (!p["is_on"].as<bool>()) { out["off"] = p["off_message"].c_str(); return jsonOut(HttpStatus::OK, out); }

        // mig 5420: a search and a page in turn (either queue empty → the other), so the old list keeps moving
        // while the new searches find more.
        // only an app that can run them (1.11+ sends {"searches": true}) gets searches; 1.10 keeps getting pages
        bool canSearch = false;
        try { auto b = json::parse(request.getBody().empty() ? "{}" : request.getBody()); canSearch = b.is_object() && b.value("searches", false); }
        catch (...) {}
        const bool searchTurn = canSearch && std::string(p["next_kind"].c_str()) == "search";
        auto claimSearch = [&]() -> bool {
            auto c = db->query(
                "UPDATE paper_searches s SET claimed_at = now(), claimed_device_id = $1::int "
                " WHERE s.id = (SELECT q.id FROM paper_searches q JOIN paper_search_terms t ON t.id = q.term_id, paper_fetch_policy pp "
                "                WHERE pp.id = 1 AND q.status = 'queued' AND t.is_on "
                "                  AND (q.claimed_at IS NULL OR q.claimed_at < now() - make_interval(secs => pp.search_timeout_seconds + 60)) "
                "                ORDER BY t.fetch_priority, t.sort_order, q.date_start, q.location, q.id LIMIT 1 FOR UPDATE OF q SKIP LOCKED) "
                "RETURNING s.id, s.location, s.date_start::text AS ds, s.date_end::text AS de, (s.date_end - s.date_start) AS days, "
                "          (SELECT keyword FROM paper_search_terms WHERE id = s.term_id) AS keyword",
                {std::to_string(deviceId)});
            if (c.empty()) return false;
            const auto& r = c[0];
            const std::string sid = r["id"].c_str();
            std::string url = p["search_url_template"].c_str();
            auto put = [&url](const std::string& key, const std::string& val) {
                if (auto at = url.find(key); at != std::string::npos) url.replace(at, key.size(), val);
            };
            std::string kw;   // Newspapers.com's own form: spaces as +, quotes as %22
            for (unsigned char ch : std::string(r["keyword"].c_str())) {
                if (std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_') kw.push_back(static_cast<char>(ch));
                else if (ch == ' ') kw.push_back('+');
                else { char b[4]; std::snprintf(b, sizeof b, "%%%02X", ch); kw += b; }
            }
            put("{keyword}", kw);
            put("{start}", r["ds"].c_str());
            put("{end}", r["de"].c_str());
            put("{location}", r["location"].c_str());
            // a range of a month or less is listed whole however big — it can't usefully be cut again
            const std::string split = r["days"].as<int>() <= 31 ? "1000000000" : p["search_split_over"].c_str();
            std::string script = p["search_script"].c_str();
            for (std::string::size_type at; (at = script.find("__SPLIT__")) != std::string::npos;) script.replace(at, 9, split);
            for (std::string::size_type at; (at = script.find("__ID__")) != std::string::npos;) script.replace(at, 6, "s" + sid);
            out["search"] = {{"id", "s" + sid}, {"url", url}, {"script", script},
                             {"label", std::string(r["keyword"].c_str()) + " · " + r["location"].c_str() + " · " + r["ds"].c_str() + " → " + r["de"].c_str()},
                             {"timeout_seconds", p["search_timeout_seconds"].as<int>()},
                             {"gap_seconds", p["search_gap_seconds"].as<int>()}};
            return true;
        };
        auto claimPage = [&]() -> bool {
            auto claim = db->query(
                "UPDATE paper_page_fetches f SET claimed_at = now(), claimed_device_id = $1::int "
                " WHERE f.id = (SELECT q.id FROM paper_page_fetches q "
                "                 LEFT JOIN profile_mentions m ON m.id = q.mention_id "
                "                 LEFT JOIN paper_search_hits h ON h.image_id = q.image_id, paper_fetch_policy pp "
                "                WHERE pp.id = 1 AND q.status = 'queued' AND q.priority <= pp.fetch_max_priority "
                "                  AND (q.claimed_at IS NULL OR q.claimed_at < now() - make_interval(secs => pp.claim_seconds)) "
                "                ORDER BY q.priority, COALESCE(m.published_on, h.published_on) NULLS LAST, q.id LIMIT 1 FOR UPDATE OF q SKIP LOCKED) "
                "RETURNING f.image_id",
                {std::to_string(deviceId)});
            if (claim.empty()) return false;
            const std::string id = claim[0]["image_id"].c_str();
            std::string url = p["page_url_template"].c_str();
            if (auto at = url.find("{id}"); at != std::string::npos) url.replace(at, 4, id);
            out["page"] = {{"image_id", id}, {"url", url}, {"script", p["step_script"].c_str()}};
            return true;
        };
        const bool got = searchTurn ? (claimSearch() || claimPage()) : (claimPage() || (canSearch && claimSearch()));
        if (!got) { out["none"] = p["done_message"].c_str(); return jsonOut(HttpStatus::OK, out); }
        db->query("UPDATE paper_fetch_policy SET next_kind = $1 WHERE id = 1", {out.contains("search") ? "page" : "search"});
        return jsonOut(HttpStatus::OK, out);
    } catch (const std::exception& e) {
        std::cerr << "[POST /api/paper-pages/device/next] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}

// POST /device/save — the page's JPG and its "Lighthouse" hit boxes.
Response PaperPagesController::handleSave(const Request& request) {
    long long deviceId = 0;
    Response error(HttpStatus::OK, "");
    if (!requireAdminDevice(request, &deviceId, &error)) return error;
    json body;
    if (!parseBody(request, &body, &error)) return error;
    const std::string id = body.value("image_id", "");
    if (id.empty() || id.size() > 20 || id.find_first_not_of("0123456789") != std::string::npos)
        return jsonError(HttpStatus::BAD_REQUEST, "image_id required");
    try {
        auto* db = Database::getInstance();
        auto row = db->query(
            "SELECT f.id, f.status, COALESCE(pub.name, h.publication, 'Newspaper') AS paper, "
            "       COALESCE(m.published_on, h.published_on)::text AS day, COALESCE(m.page_label, h.page_label, '') AS page_label, pp.archive_subdir "
            "  FROM paper_page_fetches f LEFT JOIN profile_mentions m ON m.id = f.mention_id "
            "  LEFT JOIN publications pub ON pub.id = m.publication_id "
            "  LEFT JOIN paper_search_hits h ON h.image_id = f.image_id, paper_fetch_policy pp "
            " WHERE pp.id = 1 AND f.image_id = $1", {id});
        if (row.empty()) return jsonError(HttpStatus::NOT_FOUND, "not a page on the list");
        const auto& r = row[0];

        const std::string bytes = base64Decode(body.value("jpg_b64", ""));
        if (bytes.size() < 10000 || bytes.compare(0, 3, "\xFF\xD8\xFF") != 0)
            return jsonError(HttpStatus::BAD_REQUEST, "not a JPEG page (" + std::to_string(bytes.size()) + " bytes)");

        const std::string title = body.value("title", "");
        std::string name = nameFromTitle(title);
        if (name.empty()) {   // the viewer title didn't parse: the mention row has the same facts
            std::string day = r["day"].is_null() ? "" : r["day"].c_str();
            for (char& c : day) if (c == '-') c = '_';
            name = fileWord(r["paper"].c_str()) + "_" + day + "_Page_" + fileWord(r["page_label"].c_str()) + ".jpg";
        }
        const std::string dir = std::string(kArchive) + "/" + r["archive_subdir"].c_str();
        mkdir(dir.c_str(), 02775);
        const std::string path = dir + "/" + name;
        struct stat st {};
        const bool had = stat(path.c_str(), &st) == 0 && st.st_size > 0;   // the laptop already brought it
        if (!had) {
            const std::string tmp = path + ".part";
            std::ofstream f(tmp, std::ios::binary);
            if (!f.is_open()) return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "could not write the page");
            f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            f.close();
            if (!f || std::rename(tmp.c_str(), path.c_str()) != 0)
                return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "could not write the page");
        }
        // Same shape as the runner's lh_hits_NNNN.json: {image_id: {w, h, title, hits}}.
        json rec = {{"w", body.contains("w") ? body["w"] : json(nullptr)},
                    {"h", body.contains("h") ? body["h"] : json(nullptr)},
                    {"title", title},
                    {"hits", body.contains("hits") && body["hits"].is_array() ? body["hits"] : json::array()}};
        std::ofstream hf(dir + "/lh_hits_phone_" + id + ".json");
        hf << json{{id, rec}}.dump();
        hf.close();

        db->query("UPDATE paper_page_fetches SET status = 'saved', saved_at = now(), title = NULLIF($2, ''), "
                  "       file_name = $3, bytes = $4::int, hit_count = $5::int, claimed_device_id = $6::int, last_error = NULL "
                  " WHERE id = $1::int",
                  {r["id"].c_str(), title, name, std::to_string(bytes.size()),
                   std::to_string(rec["hits"].size()), std::to_string(deviceId)});
        auto left = db->query("SELECT count(*) FROM paper_page_fetches f, paper_fetch_policy pp "
                              " WHERE pp.id = 1 AND f.status = 'queued' AND f.priority <= pp.fetch_max_priority");
        return jsonOut(HttpStatus::OK, {{"file", name}, {"already_had", had},
                                        {"remaining", left[0][0].as<long long>()}});
    } catch (const std::exception& e) {
        std::cerr << "[POST /api/paper-pages/device/save] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}

// POST /device/fail — back in the queue; after max_attempts it's given up
// (status failed, still listed with its last error).
Response PaperPagesController::handleFail(const Request& request) {
    long long deviceId = 0;
    Response error(HttpStatus::OK, "");
    if (!requireAdminDevice(request, &deviceId, &error)) return error;
    json body;
    if (!parseBody(request, &body, &error)) return error;
    const std::string id = body.value("image_id", "");
    if (id.size() > 1 && id[0] == 's') {   // a search (mig 5420): the app sends its id as "s<id>"
        const std::string sid = id.substr(1);
        if (sid.find_first_not_of("0123456789") != std::string::npos) return jsonError(HttpStatus::BAD_REQUEST, "bad search id");
        try {
            const bool free = body.value("no_attempt", false);
            auto r = Database::getInstance()->query(
                "UPDATE paper_searches s SET claimed_at = NULL, last_error = left($2, 500), "
                "       attempts = s.attempts + CASE WHEN $3::bool THEN 0 ELSE 1 END, "
                "       status = CASE WHEN NOT $3::bool AND s.attempts + 1 >= pp.max_attempts THEN 'failed' ELSE 'queued' END "
                "  FROM paper_fetch_policy pp WHERE pp.id = 1 AND s.id = $1::int AND s.status = 'queued' RETURNING s.attempts, s.status",
                {sid, body.value("error", ""), free ? "true" : "false"});
            if (r.empty()) return jsonOut(HttpStatus::OK, {{"attempts", 0}, {"given_up", false}});
            return jsonOut(HttpStatus::OK, {{"attempts", r[0]["attempts"].as<int>()},
                                            {"given_up", std::string(r[0]["status"].c_str()) == "failed"}});
        } catch (const std::exception& e) {
            std::cerr << "[POST /api/paper-pages/device/fail search] " << e.what() << std::endl;
            return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
        }
    }
    if (id.empty()) return jsonError(HttpStatus::BAD_REQUEST, "image_id required");
    try {
        if (body.value("no_attempt", false)) {   // signed out of Newspapers.com: not the page's fault, just release it
            Database::getInstance()->query(
                "UPDATE paper_page_fetches SET claimed_at = NULL, last_error = left($2, 500) WHERE image_id = $1 AND status = 'queued'",
                {id, body.value("error", "")});
            return jsonOut(HttpStatus::OK, {{"attempts", 0}, {"given_up", false}});
        }
        auto r = Database::getInstance()->query(
            "UPDATE paper_page_fetches f SET attempts = f.attempts + 1, last_error = left($2, 500), claimed_at = NULL, "
            "       status = CASE WHEN f.attempts + 1 >= pp.max_attempts THEN 'failed' ELSE 'queued' END "
            "  FROM paper_fetch_policy pp WHERE pp.id = 1 AND f.image_id = $1 AND f.status = 'queued' "
            "RETURNING f.attempts, f.status",
            {id, body.value("error", "")});
        if (r.empty()) return jsonOut(HttpStatus::OK, {{"attempts", 0}, {"given_up", false}});
        return jsonOut(HttpStatus::OK, {{"attempts", r[0]["attempts"].as<int>()},
                                        {"given_up", std::string(r[0]["status"].c_str()) == "failed"}});
    } catch (const std::exception& e) {
        std::cerr << "[POST /api/paper-pages/device/fail] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}

// POST /device/search-save {search_id: "s<id>", total, split?, results: [{id, paper, date, place, hits}]} (mig 5420).
// Too many hits → the date range is cut in half (two new searches).  Otherwise every hit goes into
// paper_search_hits (the inventory) and, up to fetch_until_year, onto the download list at its term's priority.
Response PaperPagesController::handleSearchSave(const Request& request) {
    long long deviceId = 0;
    Response error(HttpStatus::OK, "");
    if (!requireAdminDevice(request, &deviceId, &error)) return error;
    json body;
    if (!parseBody(request, &body, &error)) return error;
    std::string sid = body.value("search_id", "");
    if (!sid.empty() && sid[0] == 's') sid = sid.substr(1);
    if (sid.empty() || sid.size() > 12 || sid.find_first_not_of("0123456789") != std::string::npos)
        return jsonError(HttpStatus::BAD_REQUEST, "search_id required");
    const long long total = body.value("total", -1LL);
    const json results = body.contains("results") && body["results"].is_array() ? body["results"] : json::array();
    try {
        auto* db = Database::getInstance();
        auto srow = db->query("SELECT s.id, s.status, (s.date_end - s.date_start) AS days, t.keyword, t.fetch_priority "
                              "  FROM paper_searches s JOIN paper_search_terms t ON t.id = s.term_id WHERE s.id = $1::int", {sid});
        if (srow.empty()) return jsonError(HttpStatus::NOT_FOUND, "not a search on the list");
        if (std::string(srow[0]["status"].c_str()) != "queued")
            return jsonOut(HttpStatus::OK, {{"already", srow[0]["status"].c_str()}});
        if (body.value("split", false) && srow[0]["days"].as<int>() > 31) {
            db->query(
                "WITH s AS (UPDATE paper_searches SET status = 'split', total = $2::int, done_at = now(), claimed_at = NULL "
                "            WHERE id = $1::int RETURNING *) "
                "INSERT INTO paper_searches (term_id, location, date_start, date_end, parent_id) "
                "SELECT s.term_id, s.location, h.a, h.b, s.id FROM s, LATERAL (VALUES "
                "   (s.date_start, s.date_start + (s.date_end - s.date_start) / 2), "
                "   (s.date_start + (s.date_end - s.date_start) / 2 + 1, s.date_end)) h(a, b) "
                "ON CONFLICT (term_id, location, date_start, date_end) DO NOTHING",
                {sid, std::to_string(total)});
            return jsonOut(HttpStatus::OK, {{"split", true}, {"total", total}});
        }
        auto r = db->query(
            "WITH r AS (SELECT x->>'id' AS id, replace(COALESCE(x->>'paper', ''), chr(160), ' ') AS paper, "
            "                  btrim(COALESCE(x->>'date', '')) AS d, COALESCE(x->>'place', '') AS place, "
            "                  CASE WHEN x->>'hits' ~ '^[0-9]+$' THEN (x->>'hits')::int END AS hits "
            "             FROM jsonb_array_elements($1::jsonb) x WHERE x->>'id' ~ '^[0-9]{1,15}$'), "
            "     p AS (SELECT DISTINCT ON (id) id, btrim(split_part(paper, '•', 1)) AS pub, "
            "                  btrim(regexp_replace(split_part(paper, '•', 2), '^\\s*Page\\s*', '')) AS pg, "
            "                  CASE WHEN d ~ '^[A-Za-z]+, [A-Za-z]+ [0-9]{1,2}, [0-9]{4}$' "
            "                       THEN to_date(regexp_replace(d, '^[A-Za-z]+,\\s*', ''), 'FMMonth FMDD, YYYY') END AS day, "
            "                  place, hits FROM r ORDER BY id), "
            "     ins AS (INSERT INTO paper_search_hits (image_id, published_on, publication, page_label, place, hits, terms, first_search_id) "
            "             SELECT id, day, pub, pg, place, hits, ARRAY[$2::text], $3::int FROM p "
            "             ON CONFLICT (image_id) DO UPDATE SET terms = CASE WHEN $2::text = ANY(paper_search_hits.terms) "
            "                 THEN paper_search_hits.terms ELSE paper_search_hits.terms || $2::text END "
            "             RETURNING image_id, published_on, (xmax = 0) AS is_new), "
            "     q AS (INSERT INTO paper_page_fetches (image_id, status, priority) "
            "             SELECT i.image_id, 'queued', $4::int FROM ins i, paper_fetch_policy pp "
            "              WHERE pp.id = 1 AND (i.published_on IS NULL OR extract(year FROM i.published_on) <= pp.fetch_until_year) "
            "             ON CONFLICT (image_id) DO UPDATE SET priority = LEAST(paper_page_fetches.priority, EXCLUDED.priority) "
            "             RETURNING 1) "
            "SELECT count(*) AS listed, count(*) FILTER (WHERE is_new) AS new_hits, (SELECT count(*) FROM q) AS queued FROM ins",
            {results.dump(), srow[0]["keyword"].c_str(), sid, srow[0]["fetch_priority"].c_str()});
        // after fetch_until_year: listed for the owner, not downloaded
        db->query("UPDATE paper_search_hits h SET verdict = 'unsure', verdict_by = 'rule', verdict_at = now(), "
                  "       verdict_reason = 'after ' || pp.fetch_until_year || ': the page isn''t downloaded (copyright) — look on Newspapers.com' "
                  "  FROM paper_fetch_policy pp WHERE pp.id = 1 AND h.verdict IS NULL AND h.first_search_id = $1::int "
                  "   AND extract(year FROM h.published_on) > pp.fetch_until_year", {sid});
        const long long listed = r[0]["listed"].as<long long>(), fresh = r[0]["new_hits"].as<long long>();
        db->query("UPDATE paper_searches SET status = 'done', done_at = now(), claimed_at = NULL, total = $2::int, "
                  "       harvested = $3::int, new_hits = $4::int, claimed_device_id = $5::int, "
                  "       last_error = CASE WHEN $3::int < $2::int THEN 'listed ' || $3 || ' of ' || $2 ELSE NULL END "
                  " WHERE id = $1::int",
                  {sid, std::to_string(total < 0 ? listed : total), std::to_string(listed), std::to_string(fresh), std::to_string(deviceId)});
        auto left = db->query("SELECT count(*) FROM paper_searches WHERE status = 'queued'");
        return jsonOut(HttpStatus::OK, {{"listed", listed}, {"new", fresh}, {"total", total},
                                        {"searches_left", left[0][0].as<long long>()}});
    } catch (const std::exception& e) {
        std::cerr << "[POST /api/paper-pages/device/search-save] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}

// GET /public/summary — the inventory for Lighthouse in the Papers (mig 5420): where every page stands, how far the
// searches are, and the pages left out / not decided, for the owner to go through at the bottom of the page.
Response PaperPagesController::handlePublicSummary(const Request&) {
    try {
        auto* db = Database::getInstance();
        json states = json::array();
        for (const auto& r : db->query("SELECT state, count(*) AS n FROM paper_download_inventory GROUP BY 1 ORDER BY 2 DESC"))
            states.push_back({{"state", r["state"].c_str()}, {"n", r["n"].as<long long>()}});
        auto s = db->query("SELECT count(*) FILTER (WHERE status = 'queued') AS waiting, count(*) FILTER (WHERE status = 'done') AS done, "
                           "       count(*) FILTER (WHERE status = 'failed') AS failed, count(*) FILTER (WHERE status = 'split') AS split "
                           "  FROM paper_searches");
        json terms = json::array();
        for (const auto& r : db->query("SELECT keyword, searches_waiting, searches_done, searches_failed, hits_listed, new_pages FROM paper_search_progress"))
            terms.push_back({{"keyword", r["keyword"].c_str()}, {"waiting", r["searches_waiting"].as<long long>()},
                             {"done", r["searches_done"].as<long long>()}, {"failed", r["searches_failed"].as<long long>()},
                             {"listed", r["hits_listed"].as<long long>()}, {"new", r["new_pages"].as<long long>()}});
        json out_rows = json::array();
        for (const auto& r : db->query(
                 "SELECT image_id, published_on::text AS day, publication, page_label, place, verdict, verdict_reason, "
                 "       array_to_string(terms, ' · ') AS terms, COALESCE(snippet, '') AS snippet "
                 "  FROM paper_search_hits WHERE verdict IN ('left_out', 'unsure') ORDER BY published_on NULLS LAST, image_id"))
            out_rows.push_back({r["image_id"].c_str(), r["day"].is_null() ? "" : r["day"].c_str(), r["publication"].c_str(),
                                r["page_label"].c_str(), r["place"].c_str(), r["verdict"].c_str(),
                                r["verdict_reason"].is_null() ? "" : r["verdict_reason"].c_str(), r["terms"].c_str(),
                                r["snippet"].c_str()});
        json out = {{"states", states},
                    {"searches", {{"waiting", s[0]["waiting"].as<long long>()}, {"done", s[0]["done"].as<long long>()},
                                  {"failed", s[0]["failed"].as<long long>()}, {"split", s[0]["split"].as<long long>()}}},
                    {"terms", terms},
                    {"columns", {"image_id", "date", "paper", "page", "place", "verdict", "reason", "terms", "snippet"}},
                    {"not_counted", out_rows}};
        Response resp = jsonOut(HttpStatus::OK, out);
        resp.setHeader("Cache-Control", "no-cache");
        return resp;
    } catch (const std::exception& e) {
        std::cerr << "[GET /api/paper-pages/public/summary] " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}
