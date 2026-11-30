#include "FhTextsController.h"

#include <cstdlib>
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

// The other side of each text: the sender for one in, the recipient for one out.
const char* const LIST_SQL =
    "SELECT m.id, m.direction, "
    "       to_char(m.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS at, "
    "       right(regexp_replace(CASE WHEN m.direction = 'in' THEN m.from_number ELSE m.to_number END, "
    "             '[^0-9]', '', 'g'), 10) AS digits, "
    "       m.person_id, "
    "       NULLIF(btrim(COALESCE(p.first_name, '') || ' ' || COALESCE(p.last_name, '')), '') AS name, "
    "       m.body, m.status, m.opt_out_type "
    "  FROM sms_messages m LEFT JOIN persons p ON p.id = m.person_id "
    " ORDER BY m.created_at DESC, m.id DESC LIMIT 1000";

}  // namespace

void FhTextsController::registerRoutes(Router& router, const std::string& prefix) {
    router.get(prefix, [this](const Request& r) { return handleList(r); });
}

Response FhTextsController::handleList(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super"}))
        return jsonOut(denialStatus(request), {{"error", "FH Texts is for club admins."}});
    try {
        const char* num = std::getenv("TWILIO_FROM_NUMBER");
        json out = {{"number", num ? num : ""}, {"messages", json::array()}};
        for (const auto& r : Database::getInstance()->query(LIST_SQL)) {
            auto s = [&](const char* c) { return r[c].is_null() ? json(nullptr) : json(r[c].c_str()); };
            out["messages"].push_back({
                {"id", r["id"].as<long long>()},
                {"dir", r["direction"].c_str()},
                {"at", s("at")},
                {"digits", s("digits")},
                {"person_id", r["person_id"].is_null() ? json(nullptr) : json(r["person_id"].as<long long>())},
                {"name", s("name")},
                {"body", s("body")},
                {"status", s("status")},
                {"opt_out", s("opt_out_type")},
            });
        }
        return jsonOut(HttpStatus::OK, out);
    } catch (const std::exception& e) {
        std::cerr << "FhTextsController::handleList: " << e.what() << std::endl;
        return jsonOut(HttpStatus::INTERNAL_SERVER_ERROR, {{"error", "Database error"}});
    }
}
