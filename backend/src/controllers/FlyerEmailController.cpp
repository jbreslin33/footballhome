#include "FlyerEmailController.h"

#include <iostream>

#include "../database/Database.h"
#include "../third_party/json.hpp"

using nlohmann::json;

namespace {

Response jsonOut(HttpStatus s, const json& body) {
    Response r(s, body.dump());
    r.setHeader("Content-Type", "application/json; charset=utf-8");
    return r;
}

Response jsonError(HttpStatus s, const std::string& message) { return jsonOut(s, {{"error", message}}); }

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
