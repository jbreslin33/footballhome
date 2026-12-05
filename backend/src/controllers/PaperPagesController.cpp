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
                             "       page_url_template, step_script, off_message, done_message "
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
            "  FROM paper_page_fetches");
        json out = {{"policy", policy},
                    {"remaining", counts[0]["remaining"].as<long long>()},
                    {"saved_today", counts[0]["today"].as<long long>()},
                    {"saved", counts[0]["saved"].as<long long>()},
                    {"failed", counts[0]["failed"].as<long long>()}};
        if (!p["is_on"].as<bool>()) { out["off"] = p["off_message"].c_str(); return jsonOut(HttpStatus::OK, out); }

        auto claim = db->query(
            "UPDATE paper_page_fetches f SET claimed_at = now(), claimed_device_id = $1::int "
            " WHERE f.id = (SELECT q.id FROM paper_page_fetches q "
            "                 JOIN profile_mentions m ON m.id = q.mention_id, paper_fetch_policy pp "
            "                WHERE pp.id = 1 AND q.status = 'queued' "
            "                  AND (q.claimed_at IS NULL OR q.claimed_at < now() - make_interval(secs => pp.claim_seconds)) "
            "                ORDER BY m.published_on NULLS LAST, q.id LIMIT 1 FOR UPDATE OF q SKIP LOCKED) "
            "RETURNING f.image_id",
            {std::to_string(deviceId)});
        if (claim.empty()) { out["none"] = p["done_message"].c_str(); return jsonOut(HttpStatus::OK, out); }
        const std::string id = claim[0]["image_id"].c_str();
        std::string url = p["page_url_template"].c_str();
        if (auto at = url.find("{id}"); at != std::string::npos) url.replace(at, 4, id);
        out["page"] = {{"image_id", id}, {"url", url}, {"script", p["step_script"].c_str()}};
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
            "SELECT f.id, f.status, pub.name AS paper, m.published_on::text AS day, m.page_label, pp.archive_subdir "
            "  FROM paper_page_fetches f JOIN profile_mentions m ON m.id = f.mention_id "
            "  JOIN publications pub ON pub.id = m.publication_id, paper_fetch_policy pp "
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
        auto left = db->query("SELECT count(*) FROM paper_page_fetches WHERE status = 'queued'");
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
