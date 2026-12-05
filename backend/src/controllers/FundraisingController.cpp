#include "FundraisingController.h"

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

bool parseBody(const Request& request, json* body, Response* error) {
    try {
        *body = request.getBody().empty() ? json::object() : json::parse(request.getBody());
        if (!body->is_object()) *body = json::object();
        return true;
    } catch (const std::exception& e) {
        *error = jsonError(HttpStatus::BAD_REQUEST, std::string("Invalid JSON: ") + e.what());
        return false;
    }
}

long long intField(const json& body, const char* key) {
    if (!body.contains(key)) return 0;
    if (body[key].is_number()) return body[key].get<long long>();
    if (body[key].is_string()) { try { return std::stoll(body[key].get<std::string>()); } catch (...) {} }
    return 0;
}

// Text as sent; a number becomes its text (amounts may arrive either way).
std::string strField(const json& body, const char* key) {
    if (!body.contains(key)) return std::string();
    if (body[key].is_string()) return body[key].get<std::string>();
    if (body[key].is_number()) return body[key].dump();
    return std::string();
}

// "$1,250.50" → "1250.50"; anything that is not a plain amount → "".
std::string cleanAmount(const std::string& in) {
    std::string out;
    bool dot = false;
    for (char c : in) {
        if (c >= '0' && c <= '9') out += c;
        else if (c == '.' && !dot) { out += c; dot = true; }
        else if (c == '$' || c == ',' || c == ' ') continue;
        else return std::string();
    }
    if (out == "." || out.size() > 9) return std::string();
    return out;
}

}  // namespace

void FundraisingController::registerRoutes(Router& router, const std::string& prefix) {
    router.get (prefix + "/board",           [this](const Request& r) { return handleBoard(r); });
    router.post(prefix + "/project",         [this](const Request& r) { return handleProject(r); });
    router.post(prefix + "/project/archive", [this](const Request& r) { return handleArchive(r); });
    router.post(prefix + "/item",            [this](const Request& r) { return handleItem(r); });
    router.post(prefix + "/item/tick",       [this](const Request& r) { return handleTick(r); });
    router.post(prefix + "/item/delete",     [this](const Request& r) { return handleDelete(r); });
}

bool FundraisingController::gate(const Request& request, Response* error, long long* personId) {
    if (!requireBearer(request)) {
        *error = jsonError(HttpStatus::UNAUTHORIZED, "Unauthorized");
        return false;
    }
    auto* db = Database::getInstance();
    const std::string uid = std::to_string(bearerUserId(request));
    auto who = db->query("SELECT person_id FROM users WHERE id = $1::int", {uid});
    *personId = (who.empty() || who[0]["person_id"].is_null()) ? 0 : who[0]["person_id"].as<long long>();
    if (!db->query("SELECT 1 FROM admins WHERE user_id = $1::int LIMIT 1", {uid}).empty())
        return true;
    // 403, not 401 — a signed-in non-admin is not a dead session.
    *error = jsonError(HttpStatus::FORBIDDEN, "Fundraising is for club admins.");
    return false;
}

Response FundraisingController::handleBoard(const Request& request) {
    Response err(HttpStatus::OK, "");
    long long me = 0;
    if (!gate(request, &err, &me)) return err;
    try {
        auto rows = Database::getInstance()->query(R"SQL(
          SELECT json_build_object(
            'statuses', (SELECT json_agg(json_build_object('code', code, 'label', label, 'icon', icon) ORDER BY sort_order)
                           FROM fundraising_statuses),
            'projects', COALESCE((SELECT json_agg(json_build_object(
                'id', p.id, 'name', p.name, 'icon', p.icon, 'summary', p.summary, 'venue', p.venue,
                'cadence', p.cadence, 'status', p.status_code, 'goal_cents', p.goal_cents,
                'next_date', p.next_date, 'notes', p.notes,
                'items', COALESCE((SELECT json_agg(json_build_object(
                             'id', i.id, 'kind', i.kind, 'label', i.label, 'amount_cents', i.amount_cents,
                             'done', i.done_at IS NOT NULL) ORDER BY i.id)
                           FROM fundraising_items i WHERE i.project_id = p.id), '[]')
              ) ORDER BY p.sort_order, p.id)
              FROM fundraising_projects p WHERE p.archived_at IS NULL), '[]')
          )::text AS body)SQL", {});
        Response r(HttpStatus::OK, rows[0]["body"].c_str());
        r.setHeader("Content-Type", "application/json; charset=utf-8");
        return r;
    } catch (const std::exception& e) {
        std::cerr << "FundraisingController::handleBoard: " << e.what() << std::endl;
        return jsonError(HttpStatus::INTERNAL_SERVER_ERROR, "Could not load fundraising");
    }
}

// No id → a new project (name required).  With an id → only the fields
// sent change; an empty string clears an optional field.
Response FundraisingController::handleProject(const Request& request) {
    Response err(HttpStatus::OK, "");
    long long me = 0;
    if (!gate(request, &err, &me)) return err;
    json body;
    if (!parseBody(request, &body, &err)) return err;
    const long long id = intField(body, "id");
    try {
        auto* db = Database::getInstance();
        if (!id) {
            const std::string name = strField(body, "name");
            if (name.empty()) return jsonError(HttpStatus::BAD_REQUEST, "name is required");
            auto rows = db->query(
                "INSERT INTO fundraising_projects (name, sort_order) "
                "SELECT BTRIM($1), COALESCE(MAX(sort_order), 0) + 1 FROM fundraising_projects RETURNING id", {name});
            return jsonOut(HttpStatus::OK, {{"ok", true}, {"id", rows[0]["id"].as<long long>()}});
        }
        const std::string sid = std::to_string(id);
        // Text fields: column ← body key.
        const std::pair<const char*, const char*> text[] = {
            {"name", "name"}, {"icon", "icon"}, {"summary", "summary"}, {"venue", "venue"},
            {"cadence", "cadence"}, {"notes", "notes"}};
        for (const auto& [col, key] : text) {
            if (!body.contains(key)) continue;
            const std::string v = strField(body, key);
            const bool required = std::string(col) == "name" || std::string(col) == "icon";
            if (required && v.empty()) continue;
            db->query(std::string("UPDATE fundraising_projects SET ") + col + " = NULLIF(BTRIM($2), '') WHERE id = $1::bigint",
                      {sid, v});
        }
        if (body.contains("status"))
            db->query("UPDATE fundraising_projects SET status_code = $2 WHERE id = $1::bigint "
                      "   AND EXISTS (SELECT 1 FROM fundraising_statuses WHERE code = $2)", {sid, strField(body, "status")});
        if (body.contains("goal")) {
            const std::string raw = strField(body, "goal"), amt = cleanAmount(raw);
            if (!raw.empty() && amt.empty()) return jsonError(HttpStatus::BAD_REQUEST, "That goal is not an amount");
            db->query("UPDATE fundraising_projects SET goal_cents = round(NULLIF($2, '')::numeric * 100)::int WHERE id = $1::bigint",
                      {sid, amt});
        }
        if (body.contains("next_date"))
            db->query("UPDATE fundraising_projects SET next_date = NULLIF($2, '')::date WHERE id = $1::bigint",
                      {sid, strField(body, "next_date")});
        return jsonOut(HttpStatus::OK, {{"ok", true}, {"id", id}});
    } catch (const std::exception& e) {
        std::cerr << "FundraisingController::handleProject: " << e.what() << std::endl;
        return jsonError(HttpStatus::BAD_REQUEST, "Could not save that project");
    }
}

Response FundraisingController::handleArchive(const Request& request) {
    Response err(HttpStatus::OK, "");
    long long me = 0;
    if (!gate(request, &err, &me)) return err;
    json body;
    if (!parseBody(request, &body, &err)) return err;
    const long long id = intField(body, "id");
    if (!id) return jsonError(HttpStatus::BAD_REQUEST, "id is required");
    try {
        Database::getInstance()->query(
            "UPDATE fundraising_projects SET archived_at = now() WHERE id = $1::bigint AND archived_at IS NULL",
            {std::to_string(id)});
        return jsonOut(HttpStatus::OK, {{"ok", true}});
    } catch (const std::exception& e) {
        std::cerr << "FundraisingController::handleArchive: " << e.what() << std::endl;
        return jsonError(HttpStatus::BAD_REQUEST, "Could not archive that project");
    }
}

Response FundraisingController::handleItem(const Request& request) {
    Response err(HttpStatus::OK, "");
    long long me = 0;
    if (!gate(request, &err, &me)) return err;
    json body;
    if (!parseBody(request, &body, &err)) return err;
    const long long projectId = intField(body, "project_id");
    const std::string kind = strField(body, "kind"), label = strField(body, "label");
    const std::string raw = strField(body, "amount"), amt = cleanAmount(raw);
    if (!projectId || label.empty() || (kind != "todo" && kind != "income" && kind != "cost"))
        return jsonError(HttpStatus::BAD_REQUEST, "project_id, kind (todo|income|cost) and label are required");
    if (!raw.empty() && amt.empty()) return jsonError(HttpStatus::BAD_REQUEST, "That is not an amount");
    try {
        Database::getInstance()->query(
            "INSERT INTO fundraising_items (project_id, kind, label, amount_cents, created_by_person_id) "
            "VALUES ($1::bigint, $2, BTRIM($3), round(NULLIF($4, '')::numeric * 100)::int, NULLIF($5, '0')::bigint)",
            {std::to_string(projectId), kind, label, kind == "todo" ? std::string() : amt, std::to_string(me)});
        return jsonOut(HttpStatus::OK, {{"ok", true}});
    } catch (const std::exception& e) {
        std::cerr << "FundraisingController::handleItem: " << e.what() << std::endl;
        return jsonError(HttpStatus::BAD_REQUEST, "Could not add that line");
    }
}

Response FundraisingController::handleTick(const Request& request) {
    Response err(HttpStatus::OK, "");
    long long me = 0;
    if (!gate(request, &err, &me)) return err;
    json body;
    if (!parseBody(request, &body, &err)) return err;
    const long long id = intField(body, "id");
    const bool on = body.value("on", true);
    if (!id) return jsonError(HttpStatus::BAD_REQUEST, "id is required");
    try {
        Database::getInstance()->query(
            "UPDATE fundraising_items SET done_at = CASE WHEN $2 = '1' THEN COALESCE(done_at, now()) END WHERE id = $1::bigint",
            {std::to_string(id), on ? "1" : "0"});
        return jsonOut(HttpStatus::OK, {{"ok", true}});
    } catch (const std::exception& e) {
        std::cerr << "FundraisingController::handleTick: " << e.what() << std::endl;
        return jsonError(HttpStatus::BAD_REQUEST, "Could not save that tick");
    }
}

Response FundraisingController::handleDelete(const Request& request) {
    Response err(HttpStatus::OK, "");
    long long me = 0;
    if (!gate(request, &err, &me)) return err;
    json body;
    if (!parseBody(request, &body, &err)) return err;
    const long long id = intField(body, "id");
    if (!id) return jsonError(HttpStatus::BAD_REQUEST, "id is required");
    try {
        Database::getInstance()->query("DELETE FROM fundraising_items WHERE id = $1::bigint", {std::to_string(id)});
        return jsonOut(HttpStatus::OK, {{"ok", true}});
    } catch (const std::exception& e) {
        std::cerr << "FundraisingController::handleDelete: " << e.what() << std::endl;
        return jsonError(HttpStatus::BAD_REQUEST, "Could not remove that line");
    }
}
