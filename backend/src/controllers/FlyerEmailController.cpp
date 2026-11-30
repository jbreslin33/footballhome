#include "FlyerEmailController.h"

#include <iostream>
#include <map>

#include "../core/Mail.h"
#include "../database/Database.h"
#include "../models/MessageCopy.h"
#include "../third_party/json.hpp"

using nlohmann::json;

namespace {

Response jsonOut(HttpStatus s, const json& body) {
    Response r(s, body.dump());
    r.setHeader("Content-Type", "application/json; charset=utf-8");
    return r;
}

Response jsonError(HttpStatus s, const std::string& message) { return jsonOut(s, {{"error", message}}); }

// Standard base64 (the data: URL alphabet), whitespace ignored — as ClubFileController.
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
        if (bits >= 0) { out.push_back(static_cast<char>((val >> bits) & 0xFF)); bits -= 8; }
    }
    return out;
}

bool validKey(const std::string& k) {
    if (k.empty() || k.size() > 60) return false;
    for (char c : k) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

const char* const ADMINS_ONLY = "Emailing flyers is for club admins.";

const char* const RECIPIENTS_SQL =
    "SELECT r.person_id, btrim(COALESCE(p.first_name, '') || ' ' || COALESCE(p.last_name, '')) AS name, "
    "       p.first_name, "
    "       (SELECT e.email FROM person_emails e WHERE e.person_id = r.person_id "
    "         ORDER BY e.is_primary DESC NULLS LAST, e.id LIMIT 1) AS email, "
    "       (SELECT to_char(max(f.sent_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') FROM flyer_emails f "
    "         WHERE f.flyer_key = r.flyer_key AND f.person_id = r.person_id AND f.ok) AS last_sent_at "
    "  FROM flyer_email_recipients r JOIN persons p ON p.id = r.person_id "
    " WHERE r.flyer_key = $1 ORDER BY r.sort_order, r.person_id";

}  // namespace

void FlyerEmailController::registerRoutes(Router& router, const std::string& prefix) {
    router.get(prefix, [this](const Request& r) { return handleGet(r); });
    router.post(prefix, [this](const Request& r) { return handlePost(r); });
}

Response FlyerEmailController::handleGet(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super"})) return jsonError(denialStatus(request), ADMINS_ONLY);
    const std::string key = request.getQueryParam("key");
    if (!validKey(key)) return jsonError(HttpStatus::BAD_REQUEST, "key required");
    try {
        json out = {{"recipients", json::array()}};
        for (const auto& r : Database::getInstance()->query(RECIPIENTS_SQL, {key})) {
            out["recipients"].push_back({
                {"person_id", r["person_id"].as<long long>()},
                {"name", r["name"].c_str()},
                {"email", r["email"].is_null() ? json(nullptr) : json(r["email"].c_str())},
                {"last_sent_at", r["last_sent_at"].is_null() ? json(nullptr) : json(r["last_sent_at"].c_str())},
            });
        }
        return jsonOut(HttpStatus::OK, out);
    } catch (const std::exception& e) {
        std::cerr << "FlyerEmailController::handleGet: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}

Response FlyerEmailController::handlePost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super"})) return jsonError(denialStatus(request), ADMINS_ONLY);
    const long long userId = bearerUserId(request);
    json body;
    try { body = json::parse(request.getBody()); } catch (...) { return jsonError(HttpStatus::BAD_REQUEST, "Invalid JSON"); }
    const std::string key = body.value("key", std::string());
    const std::string dataUrl = body.value("image", std::string());
    if (!validKey(key)) return jsonError(HttpStatus::BAD_REQUEST, "key required");
    const auto comma = dataUrl.find(',');
    if (dataUrl.rfind("data:image/png;base64,", 0) != 0 || comma == std::string::npos)
        return jsonError(HttpStatus::BAD_REQUEST, "image must be a PNG data URL");
    const std::string png = base64Decode(dataUrl.substr(comma + 1));
    if (png.size() < 100 || png.size() > 9 * 1024 * 1024) return jsonError(HttpStatus::BAD_REQUEST, "image is empty or too big");
    std::vector<long long> ids;
    if (body.contains("person_ids") && body["person_ids"].is_array())
        for (const auto& v : body["person_ids"]) if (v.is_number_integer()) ids.push_back(v.get<long long>());
    if (ids.empty()) return jsonError(HttpStatus::BAD_REQUEST, "Pick at least one person.");
    if (!fh::mail::isConfigured()) return jsonError(HttpStatus::SERVICE_UNAVAILABLE, "Email is not set up on the server.");

    try {
        auto* db = Database::getInstance();
        auto sender = db->query(
            "SELECT btrim(COALESCE(p.first_name, '') || ' ' || COALESCE(p.last_name, '')) AS name, "
            "       (SELECT e.email FROM person_emails e WHERE e.person_id = u.person_id "
            "         ORDER BY e.is_primary DESC NULLS LAST, e.id LIMIT 1) AS email "
            "  FROM users u JOIN persons p ON p.id = u.person_id WHERE u.id = $1::int", {std::to_string(userId)});
        const std::string senderName = sender.empty() ? "" : sender[0]["name"].c_str();
        const std::string senderEmail = sender.empty() || sender[0]["email"].is_null() ? "" : sender[0]["email"].c_str();

        // Only the preset's own recipients can be mailed from here.
        std::map<long long, std::pair<std::string, std::string>> allowed;   // id → (first, email)
        for (const auto& r : db->query(RECIPIENTS_SQL, {key}))
            allowed[r["person_id"].as<long long>()] = {r["first_name"].is_null() ? "" : r["first_name"].c_str(),
                                                       r["email"].is_null() ? "" : r["email"].c_str()};
        json out = {{"sent", json::array()}, {"failed", json::array()}};
        for (long long id : ids) {
            auto it = allowed.find(id);
            std::string err, email;
            bool ok = false;
            if (it == allowed.end()) err = "not on this flyer's list";
            else if (it->second.second.empty()) err = "no email on file";
            else {
                email = it->second.second;
                MessageCopy copy;
                const auto words = copy.render("flyer_email", key, {{"first", it->second.first}, {"sender", senderName}});
                if (!words.ok()) {
                    return jsonError(HttpStatus::BAD_REQUEST, "No email words for this flyer (message_templates flyer_email/" + key + ").");
                }
                fh::mail::Message m;
                m.to = email;
                m.subject = words.subject;
                m.body = words.body;
                m.replyTo = senderEmail;
                m.attachments.push_back({key + ".png", "image/png", png});
                ok = fh::mail::sendMessage(m);
                if (!ok) err = "the email did not go out";
            }
            db->query("INSERT INTO flyer_emails (flyer_key, person_id, email, sent_by_user_id, ok, error) "
                      "VALUES ($1, $2::int, NULLIF($3, ''), $4::int, $5::boolean, NULLIF($6, ''))",
                      {key, std::to_string(id), email, std::to_string(userId), ok ? "true" : "false", err});
            if (ok) out["sent"].push_back(id);
            else out["failed"].push_back({{"person_id", id}, {"error", err}});
        }
        return jsonOut(HttpStatus::OK, out);
    } catch (const std::exception& e) {
        std::cerr << "FlyerEmailController::handlePost: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Database error");
    }
}
