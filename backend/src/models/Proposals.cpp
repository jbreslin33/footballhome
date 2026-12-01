#include "Proposals.h"

#include "../database/Database.h"

using json = nlohmann::json;

namespace {
const char* kSelect =
    "SELECT p.id, p.code, p.icon, p.title, p.summary, p.as_of::text AS as_of, "
    "       COALESCE(p.screen, '') AS screen, p.is_public, p.kind, p.todo_category_id, "
    "       s.code AS status_code, s.label AS status_label, s.icon AS status_icon, "
    "       (SELECT count(*) FROM proposal_sections ps WHERE ps.proposal_id = p.id) AS sections "
    "  FROM proposals p JOIN proposal_statuses s ON s.code = p.status_code "
    " WHERE p.is_active ";

json row(const pqxx::row& r) {
    return {
        {"code", r["code"].c_str()}, {"icon", r["icon"].c_str()},
        {"title", r["title"].c_str()}, {"summary", r["summary"].c_str()},
        {"asOf", r["as_of"].c_str()}, {"screen", r["screen"].c_str()},
        {"isPublic", r["is_public"].as<bool>()},
        {"kind", r["kind"].c_str()},
        {"status", {{"code", r["status_code"].c_str()}, {"label", r["status_label"].c_str()},
                    {"icon", r["status_icon"].c_str()}}},
        {"sections", r["sections"].as<int>()},
    };
}
}

json Proposals::list(const std::string& kind) {
    json out = json::array();
    for (const auto& r : Database::getInstance()->query(
            std::string(kSelect) + " AND p.kind = $1 ORDER BY p.sort_order, p.as_of DESC, p.code", {kind})) {
        out.push_back(row(r));
    }
    return out;
}

json Proposals::one(const std::string& code) {
    auto* db = Database::getInstance();
    auto found = db->query(std::string(kSelect) + " AND p.code = $1", {code});
    if (found.empty()) return nullptr;
    json out = row(found[0]);
    json sections = json::array();
    for (const auto& r : db->query(
            "SELECT heading, body FROM proposal_sections WHERE proposal_id = $1::int ORDER BY sort_order",
            {found[0]["id"].c_str()})) {
        sections.push_back({{"heading", r["heading"].c_str()}, {"body", r["body"].c_str()}});
    }
    out["sections"] = sections;
    if (!found[0]["todo_category_id"].is_null()) {
        out["checklist"] = checklist(found[0]["todo_category_id"].as<int>());
    }
    return out;
}

// 🗂 A project's to-dos (mig 4102): every person_todos row in its category, whoever holds it, in due order.
json Proposals::checklist(int categoryId) {
    json out = json::array();
    for (const auto& r : Database::getInstance()->query(
            "SELECT t.id, t.person_id, t.body, t.title, to_char(t.due_on, 'YYYY-MM-DD') AS due_on, "
            "       (t.done_at IS NOT NULL) AS done, "
            "       COALESCE(NULLIF(btrim(COALESCE(pe.nickname, pe.first_name, '')), ''), '') "
            "         || CASE WHEN pe.last_name IS NULL THEN '' ELSE ' ' || pe.last_name END AS holder "
            "  FROM person_todos t LEFT JOIN persons pe ON pe.id = t.person_id "
            " WHERE t.category_id = $1::int "
            " ORDER BY t.due_on NULLS LAST, t.id",
            {std::to_string(categoryId)})) {
        out.push_back({{"id", r["id"].as<long long>()}, {"personId", r["person_id"].as<long long>()},
                       {"body", r["body"].c_str()}, {"title", r["title"].is_null() ? "" : r["title"].c_str()},   // mig 5205
                       {"dueOn", r["due_on"].is_null() ? "" : r["due_on"].c_str()},
                       {"done", r["done"].as<bool>()}, {"holder", r["holder"].c_str()}});
    }
    return out;
}

json Proposals::onePublic(const std::string& code) {
    json p = one(code);
    if (p.is_null() || !p.value("isPublic", false)) return nullptr;
    return p;
}

json Proposals::copy() {
    json out = json::object();
    for (const auto& r : Database::getInstance()->query(
            "SELECT tier, body FROM message_templates WHERE kind = 'proposals' AND is_active")) {
        out[r["tier"].c_str()] = r["body"].c_str();
    }
    return out;
}

json Proposals::recipients() {
    json out = json::array();
    for (const auto& r : Database::getInstance()->query(
            "SELECT id, name, role, COALESCE(email, '') AS email FROM proposal_recipients "
            " WHERE is_active ORDER BY sort_order, id")) {
        out.push_back({{"id", r["id"].as<int>()}, {"name", r["name"].c_str()},
                       {"role", r["role"].c_str()}, {"email", r["email"].c_str()}});
    }
    return out;
}

bool Proposals::setRecipientEmail(int id, const std::string& email) {
    auto done = Database::getInstance()->query(
        "UPDATE proposal_recipients SET email = NULLIF(btrim($2), '') WHERE id = $1::int AND is_active RETURNING id",
        {std::to_string(id), email});
    return !done.empty();
}
