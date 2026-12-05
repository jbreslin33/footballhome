#include "Invoice.h"

#include <map>
#include <sstream>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <vector>
#include <iostream>
#include <sstream>
#include <iomanip>

#include "../database/Database.h"
#include "MessageCopy.h"

using nlohmann::json;

namespace {

std::string str(const pqxx::row& r, const char* col) {
    return r[col].is_null() ? std::string() : r[col].c_str();
}
double num(const pqxx::row& r, const char* col) {
    return r[col].is_null() ? 0.0 : r[col].as<double>();
}
json numOrNull(const pqxx::row& r, const char* col) {
    if (r[col].is_null()) return nullptr;
    return r[col].as<double>();
}
std::string money2(double v) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(2) << v;
    return o.str();
}
double round2(double v) { return std::round(v * 100.0) / 100.0; }
// "$1,588" / "$574.98" — thousands commas, cents only when there are any.
std::string moneyShort(double v) {
    const long long cents = std::llround(v * 100.0);
    std::string whole = std::to_string(cents / 100);
    for (int i = static_cast<int>(whole.size()) - 3; i > 0; i -= 3) whole.insert(static_cast<size_t>(i), ",");
    char c[4]; std::snprintf(c, sizeof c, "%02lld", cents % 100);
    return "$" + whole + (cents % 100 ? std::string(".") + c : std::string());
}

std::string s(const json& j, const char* key, const std::string& dflt = "") {
    if (!j.contains(key) || j[key].is_null()) return dflt;
    if (j[key].is_string()) return j[key].get<std::string>();
    if (j[key].is_number()) { std::ostringstream o; o << j[key].get<double>(); return o.str(); }
    if (j[key].is_boolean()) return j[key].get<bool>() ? "true" : "false";
    return dflt;
}
bool hasNum(const json& j, const char* key) {
    if (!j.contains(key) || j[key].is_null()) return false;
    if (j[key].is_number()) return true;
    if (j[key].is_string()) { try { std::stod(j[key].get<std::string>()); return true; } catch (...) {} }
    return false;
}
bool isIsoDate(const std::string& d) {
    if (d.size() != 10 || d[4] != '-' || d[7] != '-') return false;
    for (size_t i = 0; i < d.size(); ++i) if (i != 4 && i != 7 && !std::isdigit(static_cast<unsigned char>(d[i]))) return false;
    return true;
}
double n(const json& j, const char* key, double dflt = 0.0) {
    if (!hasNum(j, key)) return dflt;
    return j[key].is_number() ? j[key].get<double>() : std::stod(j[key].get<std::string>());
}

}  // namespace

Invoice::Invoice() : db_(Database::getInstance()) {}

// ── read ───────────────────────────────────────────────────────────────────

json Invoice::openPlans(long long issuerId, int year, int number) {
    // A plan can be told to start on a later sheet (mig 1136, owner
    // 2026-11-06: smoothing invoices under $2,000): until the sheet being
    // created reaches starts_invoice_year/number it is skipped.
    auto rows = db_->query(R"SQL(
        SELECT p.id, p.category, p.description, p.total_amount, p.installment_count, p.show_total, p.budget_line_id,
               COALESCE(MAX(l.installment_no), 0) AS used, COALESCE(SUM(l.amount), 0) AS billed
          FROM invoice_installment_plans p
          LEFT JOIN invoice_lines l ON l.plan_id = p.id
         WHERE p.issuer_id = $1::int
           AND ($2::int = 0 OR p.starts_invoice_number IS NULL
                OR (p.starts_invoice_year, p.starts_invoice_number) <= ($2::int, $3::int))
         GROUP BY p.id
        HAVING COALESCE(MAX(l.installment_no), 0) < p.installment_count
         ORDER BY p.created_at, p.id)SQL", {std::to_string(issuerId), std::to_string(year), std::to_string(number)});
    json out = json::array();
    for (const auto& r : rows) {
        const int count = r["installment_count"].as<int>();
        const double total = num(r, "total_amount");
        // What each payment still to come is.  An evenly billed plan keeps
        // total / count.  A plan whose total changed after payments went out
        // (mig 5423, Veo: +$1,198 after 1 of 7 was sent) spreads what is left
        // over the payments left — sent sheets are never re-priced.
        const int used = r["used"].as<int>();
        const double billed = num(r, "billed");
        double per = round2(total / count);
        if (std::fabs(billed - per * used) > 0.02 && count > used) per = round2((total - billed) / (count - used));
        out.push_back({
            {"id", r["id"].as<long long>()},
            {"category", str(r, "category")},
            {"description", str(r, "description")},
            {"total_amount", total},
            {"installment_count", count},
            {"show_total", r["show_total"].as<bool>()},
            {"budget_line_id", r["budget_line_id"].is_null() ? json(nullptr) : json(r["budget_line_id"].as<long long>())},
            {"used", r["used"].as<int>()},
            {"next_no", r["used"].as<int>() + 1},
            {"billed", billed},
            {"per_amount", per},
        });
    }
    return out;
}

int Invoice::nextNumber(long long issuerId, int year) {
    auto rows = db_->query(R"SQL(
        SELECT COALESCE(MAX(invoice_number), 0) AS hi,
               COALESCE(MAX(invoice_number) FILTER (WHERE issuer_id = $1::int), 0) AS mine
          FROM invoices WHERE invoice_year = $2::int)SQL",
        {std::to_string(issuerId), std::to_string(year)});
    if (rows.empty()) return 1;
    const int hi = rows[0]["hi"].as<int>(), mine = rows[0]["mine"].as<int>();
    if (hi == 0) return 1;
    return mine >= hi ? hi + 1 : hi;
}

void Invoice::ensureAutoDrafts() {
    // Owner 2026-10-12: "i should not even have to hit new invoice right? it
    // should auto make them but be editable" … "that should be default
    // showing invoices weak leading up and until sent to julian."  For every
    // issuer flagged auto_create, the period the club is about to invoice —
    // dueNumber(): its draft appears a week before its due Friday — gets a
    // draft the first time the board is opened past the issuer's latest
    // number.  Numbers at or behind the latest are never touched, so
    // Jamie's season gap stays a gap and a finalled period is not
    // re-drafted.
    auto rows = db_->query(R"SQL(
        WITH now_p AS (
            SELECT invoice_year AS y,
                   (anchor_number + FLOOR((CURRENT_DATE - anchor_start - 7)::numeric / period_days))::int AS n
              FROM invoice_period_policies WHERE invoice_year = EXTRACT(YEAR FROM CURRENT_DATE)::int
        )
        SELECT i.id, p.y, p.n
          FROM invoice_issuers i
          CROSS JOIN now_p p
         WHERE i.is_active AND i.auto_create AND p.n >= 1
           AND p.n > COALESCE((SELECT MAX(v.invoice_number) FROM invoices v
                                WHERE v.issuer_id = i.id AND v.invoice_year = p.y), 0)
         ORDER BY i.id)SQL");
    for (const auto& r : rows) {
        try {
            std::string err;
            if (createNumbered(r["id"].as<long long>(), r["y"].as<int>(), r["n"].as<int>(), "", &err) <= 0 && !err.empty())
                std::cerr << "[invoices auto] issuer " << r["id"].c_str() << " #" << r["n"].c_str() << ": " << err << std::endl;
        } catch (const std::exception& e) {
            // Two admins opening the board at once: the UNIQUE on (issuer,
            // year, number) lets one insert through and lands the other here.
            std::cerr << "[invoices auto] issuer " << r["id"].c_str() << " #" << r["n"].c_str() << ": " << e.what() << std::endl;
        }
    }
}

json Invoice::board() {
    ensureAutoDrafts();
    json out;
    out["bill_to"] = nullptr;
    {
        auto rows = db_->query("SELECT organization, contact_name, address, city_state_zip, email, email_label, email_to_name FROM invoice_bill_to WHERE is_default ORDER BY id LIMIT 1");
        if (!rows.empty()) {
            const auto& r = rows[0];
            out["bill_to"] = {{"organization", str(r, "organization")}, {"contact_name", str(r, "contact_name")},
                              {"address", str(r, "address")}, {"city_state_zip", str(r, "city_state_zip")},
                              {"email", str(r, "email")}, {"email_label", str(r, "email_label")}, {"email_to_name", str(r, "email_to_name")}};
        }
    }
    out["categories"] = json::array();
    for (const auto& r : db_->query("SELECT code, label FROM invoice_line_categories ORDER BY sort_order, code"))
        out["categories"].push_back({{"code", str(r, "code")}, {"label", str(r, "label")}});

    const int year = db_->query("SELECT EXTRACT(YEAR FROM CURRENT_DATE)::int AS y")[0]["y"].as<int>();
    out["year"] = year;

    // The one invoice the club is dealing with now (owner 2026-10-12: "we
    // are ONLY worried about the invoicess that ended oct 8 and were due
    // oct 9 … default showing invoices weak leading up and until sent to
    // julian"): the period whose due Friday is within a week — from the
    // last week of the period until its sheet is marked Final (sent).
    // The page opens it and tags it; nothing else gets the spotlight.
    out["due_year"] = nullptr;
    out["due_number"] = nullptr;
    {
        auto due = db_->query(R"SQL(
            SELECT invoice_year AS y,
                   (anchor_number + FLOOR((CURRENT_DATE - anchor_start - 7)::numeric / period_days))::int AS n
              FROM invoice_period_policies WHERE invoice_year = EXTRACT(YEAR FROM CURRENT_DATE)::int)SQL");
        if (!due.empty() && due[0]["n"].as<int>() >= 1) {
            out["due_year"] = due[0]["y"].as<int>();
            out["due_number"] = due[0]["n"].as<int>();
        }
    }

    out["issuers"] = json::array();
    auto issuers = db_->query(R"SQL(
        SELECT i.id, i.person_id, i.file_slug, i.address, i.city_state_zip, i.phone, i.payable_to,
               i.duty_description, i.hourly_rate, i.bills_expenses,
               BTRIM(COALESCE(p.first_name,'') || ' ' || COALESCE(p.last_name,'')) AS name
          FROM invoice_issuers i JOIN persons p ON p.id = i.person_id
         WHERE i.is_active ORDER BY i.sort_order, i.id)SQL");
    for (const auto& r : issuers) {
        const long long id = r["id"].as<long long>();
        json j = {
            {"id", id}, {"person_id", r["person_id"].as<long long>()}, {"name", str(r, "name")},
            {"file_slug", str(r, "file_slug")}, {"address", str(r, "address")},
            {"city_state_zip", str(r, "city_state_zip")}, {"phone", str(r, "phone")},
            {"payable_to", str(r, "payable_to")}, {"duty_description", str(r, "duty_description")},
            {"hourly_rate", numOrNull(r, "hourly_rate")}, {"bills_expenses", r["bills_expenses"].as<bool>()},
            {"next_number", nextNumber(id, year)},
            {"open_plans", openPlans(id)},
            {"invoices", json::array()},
        };
        auto invs = db_->query(R"SQL(
            SELECT v.id, v.invoice_year, v.invoice_number, v.invoice_date::text AS invoice_date, v.is_final,
                   v.period_start::text AS period_start, v.period_end::text AS period_end,
                   to_char(date_trunc('week', v.period_start + 6)::date,  'FMMM/FMDD') AS week1,
                   to_char(date_trunc('week', v.period_start + 13)::date, 'FMMM/FMDD') AS week2,
                   COALESCE((SELECT SUM(amount) FROM invoice_lines l WHERE l.invoice_id = v.id), 0) AS total,
                   COALESCE((SELECT SUM(quantity) FROM invoice_lines l WHERE l.invoice_id = v.id AND l.category = 'labor'), 0) AS hours
              FROM invoices v WHERE v.issuer_id = $1::int
             ORDER BY v.invoice_year DESC, v.invoice_number DESC, v.id DESC)SQL", {std::to_string(id)});
        for (const auto& v : invs) {
            j["invoices"].push_back({
                {"id", v["id"].as<long long>()}, {"year", v["invoice_year"].as<int>()},
                {"number", v["invoice_number"].as<int>()}, {"date", str(v, "invoice_date")},
                {"is_final", v["is_final"].as<bool>()}, {"total", num(v, "total")}, {"hours", num(v, "hours")},
                {"week1", str(v, "week1")}, {"week2", str(v, "week2")},
                {"period_start", str(v, "period_start")}, {"period_end", str(v, "period_end")},
            });
        }
        out["issuers"].push_back(j);
    }
    return out;
}

json Invoice::get(long long invoiceId) {
    auto rows = db_->query(R"SQL(
        SELECT v.id, v.issuer_id, v.invoice_year, v.invoice_number, v.invoice_date::text AS invoice_date,
               to_char(v.invoice_date, 'MM/DD/YYYY') AS date_us, v.is_final, v.note,
               v.period_start::text AS period_start, v.period_end::text AS period_end, v.link_url, v.public_slug::text AS public_slug,
               (SELECT e.email FROM person_emails e WHERE e.person_id = p.id ORDER BY e.is_primary DESC, e.id LIMIT 1) AS issuer_email,
               to_char(date_trunc('week', v.period_start + 6)::date,  'FMMM/FMDD') AS week1,
               to_char(date_trunc('week', v.period_start + 13)::date, 'FMMM/FMDD') AS week2,
               COALESCE(p.last_name,'') AS last_name, COALESCE(p.first_name,'') AS first_name,
               i.file_slug, i.address, i.city_state_zip, i.phone, i.payable_to, i.duty_description, i.hourly_rate, i.bills_expenses,
               i.person_id AS issuer_person_id,
               BTRIM(COALESCE(p.first_name,'') || ' ' || COALESCE(p.last_name,'')) AS name
          FROM invoices v JOIN invoice_issuers i ON i.id = v.issuer_id JOIN persons p ON p.id = i.person_id
         WHERE v.id = $1::int)SQL", {std::to_string(invoiceId)});
    if (rows.empty()) return json::object();
    const auto& r = rows[0];
    json out = {
        {"id", invoiceId}, {"issuer_id", r["issuer_id"].as<long long>()},
        {"year", r["invoice_year"].as<int>()}, {"number", r["invoice_number"].as<int>()},
        {"date", str(r, "invoice_date")}, {"date_us", str(r, "date_us")},
        {"is_final", r["is_final"].as<bool>()}, {"note", str(r, "note")},
        {"period_start", str(r, "period_start")}, {"period_end", str(r, "period_end")},
        {"week1", str(r, "week1")}, {"week2", str(r, "week2")}, {"link_url", str(r, "link_url")},
        {"public_slug", str(r, "public_slug")},
        {"title", "Invoice #" + std::to_string(r["invoice_number"].as<int>()) + " " + str(r, "week1") + " & " + str(r, "week2")
                  + ", " + str(r, "last_name") + ", " + str(r, "first_name")},
        {"issuer", {
            {"name", str(r, "name")}, {"file_slug", str(r, "file_slug")}, {"address", str(r, "address")},
            {"email", str(r, "issuer_email")}, {"person_id", r["issuer_person_id"].as<long long>()},
            {"city_state_zip", str(r, "city_state_zip")}, {"phone", str(r, "phone")}, {"payable_to", str(r, "payable_to")},
            {"duty_description", str(r, "duty_description")}, {"hourly_rate", numOrNull(r, "hourly_rate")},
            {"bills_expenses", r["bills_expenses"].as<bool>()},
        }},
        {"file_name", "Invoice" + str(r, "file_slug") + "-" + std::to_string(r["invoice_year"].as<int>()) + "." + std::to_string(r["invoice_number"].as<int>()) + ".pdf"},
        {"lines", json::array()},
    };
    {
        auto bt = db_->query("SELECT organization, contact_name, address, city_state_zip, email, email_label, email_to_name FROM invoice_bill_to WHERE is_default ORDER BY id LIMIT 1");
        out["bill_to"] = bt.empty() ? json(nullptr)
            : json{{"organization", str(bt[0], "organization")}, {"contact_name", str(bt[0], "contact_name")},
                   {"address", str(bt[0], "address")}, {"city_state_zip", str(bt[0], "city_state_zip")},
                   {"email", str(bt[0], "email")}, {"email_label", str(bt[0], "email_label")}, {"email_to_name", str(bt[0], "email_to_name")}};
    }
    double total = 0;
    MessageCopy planCopy;
    auto lines = db_->query(R"SQL(
        SELECT l.id, l.category, c.label AS category_label, l.description, l.quantity, l.rate, l.amount,
               l.plan_id, l.installment_no, l.sort_order, COALESCE(l.budget_line_id, p.budget_line_id) AS budget_line_id,
               p.installment_count, COALESCE(l.plan_total_printed, p.total_amount) AS plan_total, p.show_total,
               (SELECT COUNT(*) FROM ref_fee_payments rp WHERE rp.invoice_line_id = l.id) AS ref_games,
               -- Which sections a referees line pays for (mig 1138): its games'
               -- policies — on this line or any payment of the same plan — plus
               -- a section set on the plan or the line (hand lines: women's fee).
               (SELECT string_agg(cs.invoice_label, ', ' ORDER BY cs.sort_order) FROM club_sections cs
                 WHERE l.category = 'referees' AND cs.id IN (
                       SELECT pol.club_section_id FROM ref_fee_payments rp JOIN ref_fee_policies pol ON pol.id = rp.policy_id
                        WHERE rp.invoice_line_id = l.id
                           OR rp.invoice_line_id IN (SELECT x.id FROM invoice_lines x WHERE x.plan_id = l.plan_id)
                       UNION SELECT p.club_section_id UNION SELECT l.club_section_id)) AS ref_sections,
               l.line_date::text AS line_date,
               (CASE WHEN l.line_date BETWEEN v.period_start AND v.period_end THEN l.line_date
                     ELSE COALESCE(v.period_start, v.invoice_date) END)::text AS day
          FROM invoice_lines l
          JOIN invoices v ON v.id = l.invoice_id
          JOIN invoice_line_categories c ON c.code = l.category
          LEFT JOIN invoice_installment_plans p ON p.id = l.plan_id
         WHERE l.invoice_id = $1::int
         ORDER BY (l.category <> 'labor'), c.sort_order, l.sort_order, l.id)SQL", {std::to_string(invoiceId)});
    for (const auto& l : lines) {
        const double amount = num(l, "amount");
        total += amount;
        std::string printed = str(l, "description");
        if (!l["plan_id"].is_null() && !l["installment_no"].is_null()) {
            // Instalment k of N always says what it is a part of (mig 714;
            // owner 2026-10-26: "top soil 3 of 4 at 397 … you need to put
            // the increment and total … it looks like 4 payments of 397").
            const std::string k = std::to_string(l["installment_no"].as<int>());
            const std::string n = std::to_string(l["installment_count"].as<int>());
            const auto r = planCopy.render("invoices", "plan_line",
                {{"description", printed}, {"k", k}, {"n", n}, {"total", moneyShort(num(l, "plan_total"))}});
            printed = r.ok() ? r.body : printed + " " + k + " of " + n + " · " + moneyShort(num(l, "plan_total")) + " total";
        }
        out["lines"].push_back({
            {"id", l["id"].as<long long>()}, {"category", str(l, "category")}, {"category_label", str(l, "category_label")},
            {"description", str(l, "description")}, {"printed", printed},
            {"quantity", num(l, "quantity")}, {"rate", numOrNull(l, "rate")}, {"amount", amount},
            {"plan_id", l["plan_id"].is_null() ? json(nullptr) : json(l["plan_id"].as<long long>())},
            {"installment_no", l["installment_no"].is_null() ? json(nullptr) : json(l["installment_no"].as<int>())},
            {"installment_count", l["installment_count"].is_null() ? json(nullptr) : json(l["installment_count"].as<int>())},
            {"budget_line_id", l["budget_line_id"].is_null() ? json(nullptr) : json(l["budget_line_id"].as<long long>())},
            {"ref_games", l["ref_games"].as<long long>()},
            {"ref_sections", str(l, "ref_sections")},
            {"plan_total", l["plan_total"].is_null() ? json(nullptr) : json(num(l, "plan_total"))},
            {"sort_order", l["sort_order"].as<int>()},
            // Every line has a day (mig 703; owner 2026-10-26: "everything
            // should have a date even if artificial"): its own line_date
            // inside the window, else the window's first day.
            {"line_date", str(l, "line_date")}, {"day", str(l, "day")},
        });
    }
    out["total"] = round2(total);

    // The sheet as printed (owner 2026-10-26: "ref fees need to be
    // rolled up in actual print of invoice so the 160 … gets added to the
    // stuff from cal"): every referees line folds into ONE row — the
    // picked-games line first, hand-added ones after, descriptions joined,
    // amounts summed.  `lines` stays one entry per line for the calendar.
    out["sheet_lines"] = json::array();
    {
        // Short and one row per "k of N" (owner 2026-11-06: "text for ref desc
        // is too small. can just say refs. (Men,Women,Boys,Girls)" … "xofx"):
        // referees lines that are the same payment of their plans fold into
        // one row — "Refs (Men, Women, Boys) 1 of 2 · $1,079.42 total" — the
        // sections from the games; unsplit referees lines fold into a plain
        // "Refs (…)" row.  Copy: invoices/refs_line + plan_line.
        struct RefGroup { json row; std::vector<std::string> sections; double planTotal = 0; int k = 0, n = 0; };
        std::vector<std::string> order;
        std::map<std::string, RefGroup> groups;
        for (const auto& l : out["lines"]) {
            if (l["category"] != "referees") { out["sheet_lines"].push_back(l); continue; }
            const bool plan = l["installment_no"].is_number() && l["installment_count"].is_number();
            const std::string key = plan ? std::to_string(l["installment_no"].get<int>()) + "/" + std::to_string(l["installment_count"].get<int>()) : "-";
            auto it = groups.find(key);
            if (it == groups.end()) {
                RefGroup g; g.row = l; g.row["amount"] = 0.0; g.row["ref_games"] = 0LL;
                if (plan) { g.k = l["installment_no"].get<int>(); g.n = l["installment_count"].get<int>(); }
                it = groups.emplace(key, g).first;
                order.push_back(key);
                out["sheet_lines"].push_back(json{{"__ref", key}});
            }
            auto& g = it->second;
            g.row["amount"] = round2(g.row["amount"].get<double>() + l["amount"].get<double>());
            g.row["ref_games"] = g.row["ref_games"].get<long long>() + l["ref_games"].get<long long>();
            if (l["plan_total"].is_number()) g.planTotal += l["plan_total"].get<double>();
            std::stringstream ss(l.value("ref_sections", std::string()));
            for (std::string part; std::getline(ss, part, ',');) {
                while (!part.empty() && part.front() == ' ') part.erase(0, 1);
                if (!part.empty() && std::find(g.sections.begin(), g.sections.end(), part) == g.sections.end()) g.sections.push_back(part);
            }
        }
        // Section order follows club_sections (the SQL already ordered each line's list).
        std::vector<std::string> sectionOrder;
        for (const auto& r : db_->query("SELECT invoice_label FROM club_sections WHERE invoice_label IS NOT NULL ORDER BY sort_order"))
            sectionOrder.push_back(r["invoice_label"].c_str());
        MessageCopy refCopy;
        for (auto& sl : out["sheet_lines"]) {
            if (!sl.is_object() || !sl.contains("__ref")) continue;
            auto& g = groups[sl["__ref"].get<std::string>()];
            std::string secs;
            for (const auto& name : sectionOrder)
                if (std::find(g.sections.begin(), g.sections.end(), name) != g.sections.end()) secs += (secs.empty() ? "" : ", ") + name;
            const auto head = refCopy.render("invoices", "refs_line", {{"sections", secs}});
            std::string printed = head.ok() ? head.body : (secs.empty() ? std::string("Refs") : "Refs (" + secs + ")");
            if (g.n > 0) {
                const auto r = refCopy.render("invoices", "plan_line",
                    {{"description", printed}, {"k", std::to_string(g.k)}, {"n", std::to_string(g.n)}, {"total", moneyShort(g.planTotal)}});
                printed = r.ok() ? r.body : printed + " " + std::to_string(g.k) + " of " + std::to_string(g.n) + " · " + moneyShort(g.planTotal) + " total";
            }
            g.row["printed"] = printed;
            g.row["quantity"] = 1; g.row["rate"] = g.row["amount"];
            sl = g.row;
        }
    }

    // Each billed referee fee on its game day (mig 703) — the 📅 calendar
    // adds them up per day; a fee dated outside the window sits on its
    // first day, like an undated line.
    out["ref_items"] = json::array();
    for (const auto& rp : db_->query(R"SQL(
        SELECT rp.invoice_line_id, rp.amount_usd, COALESCE(rp.opponent, '') AS opponent, rp.game_on::text AS game_on,
               (CASE WHEN rp.game_on BETWEEN v.period_start AND v.period_end THEN rp.game_on
                     ELSE COALESCE(v.period_start, v.invoice_date) END)::text AS day,
               CASE WHEN rp.league_fixture_id IS NOT NULL THEN 'fixture' ELSE 'event' END AS source,
               COALESCE(rp.league_fixture_id, rp.fh_event_id, 0) AS ref_id, COALESCE(po.label, '') AS policy_label
          FROM ref_fee_payments rp
          JOIN invoice_lines l ON l.id = rp.invoice_line_id
          JOIN invoices v ON v.id = l.invoice_id
          LEFT JOIN ref_fee_policies po ON po.id = rp.policy_id
         WHERE l.invoice_id = $1::int
         ORDER BY rp.game_on, rp.id)SQL", {std::to_string(invoiceId)})) {
        out["ref_items"].push_back({
            {"line_id", rp["invoice_line_id"].as<long long>()}, {"amount", num(rp, "amount_usd")},
            {"opponent", str(rp, "opponent")}, {"game_on", str(rp, "game_on")}, {"day", str(rp, "day")},
            {"source", str(rp, "source")}, {"ref_id", rp["ref_id"].as<long long>()}, {"policy_label", str(rp, "policy_label")},
        });
    }

    // Hours by day (mig 469).
    out["shifts"] = json::array();
    double shiftHours = 0;
    // auto_note (owner TODO 10/21: "'Manager of soccer duties' is too
    // generic for the calendar … each entry needs the real event name"):
    // a day row typed with no note — the usual-week stints above all —
    // borrows the names of the calendar events its window overlaps, so
    // the check-off reads what was actually worked.  The sheet's labor
    // line keeps the duty title; this is display only.
    auto shifts = db_->query(R"SQL(
        SELECT s.id, s.work_date::text AS work_date, to_char(s.work_date, 'Dy FMMM/FMDD') AS day_label,
               to_char(s.start_at, 'HH24:MI') AS start_at, to_char(s.end_at, 'HH24:MI') AS end_at, s.note, s.fh_event_id, s.gcal_event_id,
               (s.hours IS NOT NULL) AS flat,
               ROUND(COALESCE(s.hours, EXTRACT(EPOCH FROM (s.end_at - s.start_at)) / 3600.0), 2) AS hours,
               s.auto_adjusted, to_char(s.auto_from_start, 'HH24:MI') AS auto_from_start, to_char(s.auto_from_end, 'HH24:MI') AS auto_from_end,
               s.auto_from_hours,
               CASE WHEN s.note IS NULL AND s.fh_event_id IS NULL AND s.gcal_event_id IS NULL THEN
                   (SELECT string_agg(DISTINCT BTRIM(g.summary), ' + ')
                      FROM gcal_events g
                     WHERE g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled'
                       AND (g.starts_at AT TIME ZONE 'America/New_York')::date = s.work_date
                       AND (s.start_at IS NULL OR
                            ((g.starts_at AT TIME ZONE 'America/New_York')::time < COALESCE(s.end_at, '23:59'::time)
                             AND (g.ends_at AT TIME ZONE 'America/New_York')::time > s.start_at)))
               END AS auto_note
          FROM invoice_work_shifts s WHERE s.invoice_id = $1::int
         ORDER BY s.work_date, s.start_at, s.id)SQL", {std::to_string(invoiceId)});
    for (const auto& sh : shifts) {
        const double h = num(sh, "hours");
        shiftHours += h;
        out["shifts"].push_back({
            {"id", sh["id"].as<long long>()}, {"date", str(sh, "work_date")}, {"day_label", str(sh, "day_label")},
            {"start", str(sh, "start_at")}, {"end", str(sh, "end_at")}, {"note", str(sh, "note")}, {"hours", h},
            {"auto_note", str(sh, "auto_note")},
            {"flat", sh["flat"].as<bool>()},
            {"auto_adjusted", sh["auto_adjusted"].as<bool>()},
            {"auto_from", sh["auto_adjusted"].as<bool>()
                ? (sh["auto_from_start"].is_null() ? json(money2(num(sh, "auto_from_hours")) + " h")
                                                   : json(str(sh, "auto_from_start") + "–" + str(sh, "auto_from_end")))
                : json(nullptr)},
            {"fh_event_id", sh["fh_event_id"].is_null() ? json(nullptr) : json(sh["fh_event_id"].as<long long>())},
            {"gcal_event_id", sh["gcal_event_id"].is_null() ? json(nullptr) : json(sh["gcal_event_id"].as<long long>())},
        });
    }
    out["shift_hours"] = round2(shiftHours);
    return out;
}

json Invoice::realityCheck(long long invoiceId) {
    // Owner 2026-10-12: "we need to reality check from gcal on every load."
    // Every time a DRAFT sheet is opened, its event-backed day rows are
    // held against the calendar as it is now: a row whose event has been
    // cancelled or deleted comes off (the hours line resyncs), and a row
    // whose event moved is re-dated to the new start, keeping its length.
    // Hand-typed rows (no fh_event_id) are never
    // touched; a final sheet is left exactly as it was sent.
    json out = {{"removed", 0}, {"moved", 0}, {"removed_notes", json::array()}, {"moved_notes", json::array()}};
    auto fin = db_->query("SELECT is_final FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    if (fin.empty() || fin[0]["is_final"].as<bool>()) return out;
    restoreAutoAdjusted(invoiceId);   // re-date the real times; syncLabor re-settles below
    auto removed = db_->query(R"SQL(
        DELETE FROM invoice_work_shifts s
         USING fh_events e, gcal_events g
         WHERE s.invoice_id = $1::int AND e.id = s.fh_event_id AND g.id = e.gcal_event_id
           AND (g.deleted_at IS NOT NULL OR g.status = 'cancelled')
         RETURNING COALESCE(s.note, to_char(s.work_date, 'FMMM/FMDD')) AS note)SQL", {std::to_string(invoiceId)});
    for (const auto& r : removed) out["removed_notes"].push_back(str(r, "note"));
    // Claimed calendar rows (mig 577) ride on the gcal event directly.
    auto removedCal = db_->query(R"SQL(
        DELETE FROM invoice_work_shifts s
         USING gcal_events g
         WHERE s.invoice_id = $1::int AND g.id = s.gcal_event_id
           AND (g.deleted_at IS NOT NULL OR g.status = 'cancelled')
         RETURNING COALESCE(s.note, to_char(s.work_date, 'FMMM/FMDD')) AS note)SQL", {std::to_string(invoiceId)});
    for (const auto& r : removedCal) out["removed_notes"].push_back(str(r, "note"));
    out["removed"] = static_cast<int>(removed.size() + removedCal.size());
    // Moved: the calendar start no longer matches the row.  Timed rows keep
    // their length from the new start (unless that would pass midnight —
    // the CHECK wants end > start); flat-hours rows just take the new date.
    auto moved = db_->query(R"SQL(
        UPDATE invoice_work_shifts s
           SET work_date = (g.starts_at AT TIME ZONE 'America/New_York')::date,
               start_at  = CASE WHEN s.start_at IS NULL THEN NULL ELSE (g.starts_at AT TIME ZONE 'America/New_York')::time END,
               end_at    = CASE WHEN s.end_at IS NULL THEN NULL
                                -- untouched practice/claim end (mig 1129): the calendar's end
                                WHEN s.cal_end_at IS NOT NULL AND s.end_at = s.cal_end_at
                                 AND (g.ends_at AT TIME ZONE 'America/New_York')::date = (g.starts_at AT TIME ZONE 'America/New_York')::date
                                 AND g.ends_at > g.starts_at
                                THEN (g.ends_at AT TIME ZONE 'America/New_York')::time
                                ELSE (g.starts_at AT TIME ZONE 'America/New_York')::time + (s.end_at - s.start_at) END,
               cal_end_at = CASE WHEN s.cal_end_at IS NOT NULL AND s.end_at = s.cal_end_at
                                 AND (g.ends_at AT TIME ZONE 'America/New_York')::date = (g.starts_at AT TIME ZONE 'America/New_York')::date
                                 AND g.ends_at > g.starts_at
                                THEN (g.ends_at AT TIME ZONE 'America/New_York')::time END
          FROM fh_events e JOIN gcal_events g ON g.id = e.gcal_event_id
         WHERE s.invoice_id = $1::int AND e.id = s.fh_event_id
           AND g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled'
           AND (s.work_date <> (g.starts_at AT TIME ZONE 'America/New_York')::date
                OR (s.start_at IS NOT NULL AND s.start_at <> (g.starts_at AT TIME ZONE 'America/New_York')::time
                    -- A youth lead-in (mig 712) is not a move: "moving" it back
                    -- kept the length, the lead-in then added 30 minutes again,
                    -- and the row grew on every load.
                    AND s.start_at IS DISTINCT FROM (g.starts_at AT TIME ZONE 'America/New_York')::time - make_interval(mins => (
                        SELECT MAX(p.minutes_before)::int
                          FROM invoice_lead_in_policies p
                          JOIN fh_event_teams et ON et.fh_event_id = e.id
                          JOIN teams t ON t.id = et.team_id AND t.club_section_id = p.club_section_id
                         WHERE p.is_active AND p.event_kind = e.kind))))
           AND (s.start_at IS NULL
                OR (g.starts_at AT TIME ZONE 'America/New_York')::time + (s.end_at - s.start_at) > (g.starts_at AT TIME ZONE 'America/New_York')::time)
         RETURNING COALESCE(s.note, to_char(s.work_date, 'FMMM/FMDD')) AS note)SQL", {std::to_string(invoiceId)});
    for (const auto& r : moved) out["moved_notes"].push_back(str(r, "note"));
    auto movedCal = db_->query(R"SQL(
        UPDATE invoice_work_shifts s
           SET work_date = (g.starts_at AT TIME ZONE 'America/New_York')::date,
               start_at  = CASE WHEN s.start_at IS NULL THEN NULL ELSE (g.starts_at AT TIME ZONE 'America/New_York')::time END,
               end_at    = CASE WHEN s.end_at IS NULL THEN NULL
                                -- untouched practice/claim end (mig 1129): the calendar's end
                                WHEN s.cal_end_at IS NOT NULL AND s.end_at = s.cal_end_at
                                 AND (g.ends_at AT TIME ZONE 'America/New_York')::date = (g.starts_at AT TIME ZONE 'America/New_York')::date
                                 AND g.ends_at > g.starts_at
                                THEN (g.ends_at AT TIME ZONE 'America/New_York')::time
                                ELSE (g.starts_at AT TIME ZONE 'America/New_York')::time + (s.end_at - s.start_at) END,
               cal_end_at = CASE WHEN s.cal_end_at IS NOT NULL AND s.end_at = s.cal_end_at
                                 AND (g.ends_at AT TIME ZONE 'America/New_York')::date = (g.starts_at AT TIME ZONE 'America/New_York')::date
                                 AND g.ends_at > g.starts_at
                                THEN (g.ends_at AT TIME ZONE 'America/New_York')::time END
          FROM gcal_events g
         WHERE s.invoice_id = $1::int AND g.id = s.gcal_event_id
           AND g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled'
           AND (s.work_date <> (g.starts_at AT TIME ZONE 'America/New_York')::date
                OR (s.start_at IS NOT NULL AND s.start_at <> (g.starts_at AT TIME ZONE 'America/New_York')::time))
           AND (s.start_at IS NULL
                OR (g.starts_at AT TIME ZONE 'America/New_York')::time + (s.end_at - s.start_at) > (g.starts_at AT TIME ZONE 'America/New_York')::time)
         RETURNING COALESCE(s.note, to_char(s.work_date, 'FMMM/FMDD')) AS note)SQL", {std::to_string(invoiceId)});
    for (const auto& r : movedCal) out["moved_notes"].push_back(str(r, "note"));
    out["moved"] = static_cast<int>(moved.size() + movedCal.size());
    // Resized (owner 2026-11-06: "gcal informs fh and in turn fh informs the
    // hours on invoice"): a practice or claimed row remembers the calendar
    // end it was built with (cal_end_at, mig 1129).  While its end still
    // equals that, nobody edited it, so it follows the calendar's new end;
    // a ✏️/🟡 edit (stayed late) no longer matches and is left alone.  Games
    // bill policy hours from the start, not the calendar end — never here.
    // Runs after the move above, so a moved row is judged on its new start.
    auto resized = db_->query(R"SQL(
        UPDATE invoice_work_shifts s
           SET end_at = c.cal_end, cal_end_at = c.cal_end
          FROM (SELECT s2.id, (g.ends_at AT TIME ZONE 'America/New_York')::time AS cal_end,
                       (g.ends_at AT TIME ZONE 'America/New_York')::date = (g.starts_at AT TIME ZONE 'America/New_York')::date AS same_day
                  FROM invoice_work_shifts s2
                  LEFT JOIN fh_events e ON e.id = s2.fh_event_id
                  JOIN gcal_events g ON g.id = COALESCE(e.gcal_event_id, s2.gcal_event_id)
                 WHERE s2.invoice_id = $1::int AND COALESCE(e.kind, 'work') <> 'match'
                   AND g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled') c
         WHERE s.id = c.id AND c.same_day
           AND s.cal_end_at IS NOT NULL AND s.end_at = s.cal_end_at
           AND c.cal_end <> s.cal_end_at AND c.cal_end > s.start_at
         RETURNING COALESCE(s.note, to_char(s.work_date, 'FMMM/FMDD')) AS note)SQL", {std::to_string(invoiceId)});
    for (const auto& r : resized) out["moved_notes"].push_back(str(r, "note"));
    out["moved"] = out["moved"].get<int>() + static_cast<int>(resized.size());
    // Prefill on every open (owner 2026-10-12: "check all events and i
    // would uncheck. simple."): any period event still unanswered — no day
    // row, no ✗, no RSVP no — ✓s itself, so a draft is always the full
    // calendar minus what was unchecked.  Same for every issuer.
    std::string ignored;
    addGames(invoiceId, {}, true, &ignored);
    // …and the youth lead-in (mig 712) settles on whatever is now billed.
    syncLabor(invoiceId);
    // syncLabor leaves the hours line alone on a sheet with no day rows (old
    // sheets typed their hours by hand), so when the check took the last row
    // off, the line would keep billing the cancelled event.
    if (out["removed"].get<int>() > 0)
        db_->query(R"SQL(
            UPDATE invoice_lines l SET quantity = 0, amount = 0
             WHERE l.invoice_id = $1::int AND l.category = 'labor' AND l.rate IS NOT NULL
               AND NOT EXISTS (SELECT 1 FROM invoice_work_shifts s WHERE s.invoice_id = l.invoice_id))SQL",
            {std::to_string(invoiceId)});
    return out;
}

// ⏱ Lead-in (mig 712; owner 2026-10-26: "auto give coaches for youth 30
// minutes before start of 1st practice they attend that day"): of the
// day's billed practices whose team's section has an invoice_lead_in_
// policies row, the earliest starts that many minutes before its event;
// the rest start on their event's time.  Only untouched stints move —
// one starting on its event's time or its lead-in time — so a ✏️ edit,
// a 🟡 flat partial or a merged ⚠ Resolve window stays as set.
void Invoice::applyLeadIns(long long invoiceId) {
    db_->query(R"SQL(
        WITH ev AS (
            SELECT s.id, s.work_date, s.start_at, (g.starts_at AT TIME ZONE 'America/New_York')::time AS ev_start, pol.minutes
              FROM invoice_work_shifts s
              JOIN fh_events e ON e.id = s.fh_event_id
              JOIN gcal_events g ON g.id = e.gcal_event_id
              JOIN LATERAL (
                    SELECT MAX(p.minutes_before) AS minutes
                      FROM invoice_lead_in_policies p
                      JOIN fh_event_teams et ON et.fh_event_id = e.id
                      JOIN teams t ON t.id = et.team_id AND t.club_section_id = p.club_section_id
                     WHERE p.is_active AND p.event_kind = e.kind) pol ON pol.minutes IS NOT NULL
             WHERE s.invoice_id = $1::int AND s.start_at IS NOT NULL AND s.end_at IS NOT NULL
        ), ranked AS (
            SELECT ev.*, ROW_NUMBER() OVER (PARTITION BY work_date ORDER BY ev_start, id) AS rn FROM ev
        ), target AS (
            SELECT id, ev_start, minutes,
                   CASE WHEN rn = 1 AND ev_start >= make_interval(mins => minutes)::time
                        THEN ev_start - make_interval(mins => minutes) ELSE ev_start END AS want
              FROM ranked
        )
        UPDATE invoice_work_shifts s SET start_at = t.want
          FROM target t
         WHERE s.id = t.id AND s.start_at <> t.want AND s.end_at > t.want
           AND (s.start_at = t.ev_start OR s.start_at = t.ev_start - make_interval(mins => t.minutes)))SQL",
        {std::to_string(invoiceId)});
}

void Invoice::syncLabor(long long invoiceId) {
    // A final (sent) invoice keeps its billed hours; the days are reference
    // until Final is un-ticked (mig 478).
    auto fin = db_->query("SELECT is_final FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    if (fin.empty() || fin[0]["is_final"].as<bool>()) return;
    // From the real times every time: undo the last settle, lay the youth
    // lead-in, settle again (mig 713).
    restoreAutoAdjusted(invoiceId);
    applyLeadIns(invoiceId);
    settleOverlaps(invoiceId);
    db_->query(R"SQL(
        WITH h AS (
            SELECT COUNT(*) AS n, COALESCE(SUM(COALESCE(hours, EXTRACT(EPOCH FROM (end_at - start_at)) / 3600.0)), 0) AS hours
              FROM invoice_work_shifts WHERE invoice_id = $1::int)
        UPDATE invoice_lines l
           SET quantity = ROUND(h.hours::numeric, 2),
               amount   = CASE WHEN l.rate IS NULL THEN l.amount ELSE ROUND(ROUND(h.hours::numeric, 2) * l.rate, 2) END
          FROM h
         WHERE l.invoice_id = $1::int AND l.category = 'labor' AND h.n > 0)SQL", {std::to_string(invoiceId)});
    db_->query("UPDATE invoices SET updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId)});
}

long long Invoice::upsertShift(long long invoiceId, long long shiftId, const json& f, std::string* error) {
    // Either from + till (hours follow) or a flat number of hours (times blank).
    const std::string date = s(f, "date"), note = s(f, "note");
    std::string start = s(f, "start"), end = s(f, "end"), hours;
    if (date.empty()) { *error = "date is required"; return 0; }
    const bool timed = !start.empty() && !end.empty();
    if (!timed) {
        if (!hasNum(f, "hours") || n(f, "hours") <= 0) { *error = "enter from and till, or the hours"; return 0; }
        hours = money2(n(f, "hours")); start.clear(); end.clear();
    }
    if (db_->query("SELECT 1 FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)}).empty()) { *error = "no such invoice"; return 0; }
    try {
        if (shiftId > 0) {
            auto r = db_->query(
                "UPDATE invoice_work_shifts SET work_date = $3::date, start_at = NULLIF($4,'')::time, end_at = NULLIF($5,'')::time, "
                "       hours = NULLIF($7,'')::numeric, note = NULLIF($6,''), "
                "       auto_adjusted = false, auto_from_start = NULL, auto_from_end = NULL, auto_from_hours = NULL "
                "WHERE id = $1::int AND invoice_id = $2::int RETURNING id",
                {std::to_string(shiftId), std::to_string(invoiceId), date, start, end, note, hours});
            if (r.empty()) { *error = "no such day"; return 0; }
            syncLabor(invoiceId);
            return shiftId;
        }
        auto r = db_->query(
            "INSERT INTO invoice_work_shifts (invoice_id, work_date, start_at, end_at, hours, note) "
            "VALUES ($1::int, $2::date, NULLIF($3,'')::time, NULLIF($4,'')::time, NULLIF($6,'')::numeric, NULLIF($5,'')) RETURNING id",
            {std::to_string(invoiceId), date, start, end, note, hours});
        if (r.empty()) { *error = "could not add the day"; return 0; }
        syncLabor(invoiceId);
        return r[0]["id"].as<long long>();
    } catch (const std::exception& e) {
        // The CHECK (end_at > start_at) and bad date / time text land here.
        *error = "till must be after from";
        std::cerr << "[invoices shift] " << e.what() << std::endl;
        return 0;
    }
}

// Put every auto-adjusted stint back to the times it had before the
// settle moved it (mig 713), so the next settle starts from the truth.
void Invoice::restoreAutoAdjusted(long long invoiceId) {
    db_->query(R"SQL(
        UPDATE invoice_work_shifts
           SET start_at = auto_from_start, end_at = auto_from_end, hours = auto_from_hours,
               auto_adjusted = false, auto_from_start = NULL, auto_from_end = NULL, auto_from_hours = NULL
         WHERE invoice_id = $1::int AND auto_adjusted)SQL", {std::to_string(invoiceId)});
}

// ↔ Settle overlaps (mig 713; owner 2026-10-26: "figure it out with
// continuos but no overlap … as the defualt").  Each day, in start order:
// a stint that starts inside the running window starts where it ends
// instead; one wholly inside it is "covered" — still ticked, flat 0 h.
// The day reads as one continuous stretch, paid once.  A stint's window is
// its own from–till, else its event's start + the billed hours; untimed
// flat hours with no event can't be placed and are left alone.  Every
// change remembers the stint's prior times (auto_from_*).
void Invoice::settleOverlaps(long long invoiceId) {
    auto rows = db_->query(R"SQL(
        SELECT s.id, s.work_date::text AS d,
               EXTRACT(EPOCH FROM COALESCE(s.start_at, (g.starts_at AT TIME ZONE 'America/New_York')::time)) / 60.0 AS a,
               CASE WHEN s.end_at IS NOT NULL THEN EXTRACT(EPOCH FROM s.end_at) / 60.0 END AS b,
               COALESCE(s.hours, 0) AS hours
          FROM invoice_work_shifts s
          LEFT JOIN fh_events e ON e.id = s.fh_event_id
          LEFT JOIN gcal_events g ON g.id = COALESCE(e.gcal_event_id, s.gcal_event_id)
         WHERE s.invoice_id = $1::int
         ORDER BY s.work_date, 3, s.id)SQL", {std::to_string(invoiceId)});
    auto hhmm = [](double m) {
        const int t = static_cast<int>(std::lround(m));
        char buf[8]; std::snprintf(buf, sizeof buf, "%02d:%02d", t / 60, t % 60);
        return std::string(buf);
    };
    const std::string remember =
        "auto_adjusted = true, auto_from_start = start_at, auto_from_end = end_at, auto_from_hours = hours";
    std::string day;
    double reach = -1;   // end of the running window on `day`
    for (const auto& r : rows) {
        if (r["a"].is_null()) continue;
        const double a = r["a"].as<double>();
        double b = r["b"].is_null() ? a + num(r, "hours") * 60.0 : r["b"].as<double>();
        b = std::min(b, 24.0 * 60.0 - 1.0);   // the CHECK wants end > start; no wrap past midnight
        if (b <= a) continue;                 // 0 h / unplaceable
        const std::string d = str(r, "d");
        if (d != day) { day = d; reach = -1; }
        const std::string id = r["id"].c_str();
        if (a >= reach) { reach = b; continue; }
        if (b <= reach)
            db_->query("UPDATE invoice_work_shifts SET " + remember + ", start_at = NULL, end_at = NULL, hours = 0 WHERE id = $1::int", {id});
        else {
            db_->query("UPDATE invoice_work_shifts SET " + remember + ", start_at = $2::time, end_at = $3::time, hours = NULL WHERE id = $1::int",
                       {id, hhmm(reach), hhmm(b)});
            reach = b;
        }
    }
}

bool Invoice::removeShift(long long shiftId) {
    auto r = db_->query("DELETE FROM invoice_work_shifts WHERE id = $1::int RETURNING invoice_id", {std::to_string(shiftId)});
    if (r.empty()) return false;
    const long long invoiceId = r[0]["invoice_id"].as<long long>();
    // With no days left the hours line goes back to 0 rather than keeping a stale sum.
    auto left = db_->query("SELECT 1 FROM invoice_work_shifts WHERE invoice_id = $1::int LIMIT 1", {std::to_string(invoiceId)});
    if (left.empty()) {
        db_->query("UPDATE invoice_lines SET quantity = 0, amount = 0 WHERE invoice_id = $1::int AND category = 'labor' "
                   "AND NOT EXISTS (SELECT 1 FROM invoices v WHERE v.id = $1::int AND v.is_final)", {std::to_string(invoiceId)});
        db_->query("UPDATE invoices SET updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId)});
    } else {
        syncLabor(invoiceId);
    }
    return true;
}

long long Invoice::idForSlug(const std::string& slug) {
    if (slug.size() != 36) return 0;
    for (char c : slug) if (!(std::isxdigit(static_cast<unsigned char>(c)) || c == '-')) return 0;
    auto rows = db_->query("SELECT id FROM invoices WHERE public_slug = $1::uuid", {slug});
    return rows.empty() ? 0 : rows[0]["id"].as<long long>();
}

// The drafts the #invoices list checks on every load: the sheets still being
// worked plus the one due.  Older unticked sheets may already have gone out,
// so their totals only change when someone opens them.
std::vector<long long> Invoice::openDraftIds() {
    std::vector<long long> ids;
    for (const auto& r : db_->query("SELECT id FROM invoices WHERE NOT is_final AND period_end >= CURRENT_DATE - 7 ORDER BY id"))
        ids.push_back(r["id"].as<long long>());
    return ids;
}

long long Invoice::issuerOf(long long invoiceId) {
    auto rows = db_->query("SELECT issuer_id FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    return rows.empty() ? 0 : rows[0]["issuer_id"].as<long long>();
}

// ── write ──────────────────────────────────────────────────────────────────

long long Invoice::create(long long issuerId, const std::string& isoDate, std::string* error) {
    auto yr = db_->query("SELECT EXTRACT(YEAR FROM " + std::string(isoDate.empty() ? "CURRENT_DATE" : "$1::date") + ")::int AS y",
                         isoDate.empty() ? std::vector<std::string>{} : std::vector<std::string>{isoDate});
    const int year = yr[0]["y"].as<int>();
    return createNumbered(issuerId, year, nextNumber(issuerId, year), isoDate, error);
}

long long Invoice::createNumbered(long long issuerId, int year, int number, const std::string& isoDate, std::string* error) {
    auto iss = db_->query("SELECT duty_description, hourly_rate FROM invoice_issuers WHERE id = $1::int AND is_active", {std::to_string(issuerId)});
    if (iss.empty()) { *error = "no such issuer"; return 0; }
    // Period from the year's policy (mig 472); the invoice is dated the day
    // after the period ends (a Friday) unless a date was given.  With no
    // policy row for the year the period is left blank to be set by hand.
    auto ins = db_->query(R"SQL(
        WITH p AS (SELECT fh_invoice_period_start($2::int, $3::int) AS ps, fh_invoice_period_days($2::int) AS days)
        INSERT INTO invoices (issuer_id, invoice_year, invoice_number, invoice_date, period_start, period_end)
        SELECT $1::int, $2::int, $3::int,
               COALESCE(NULLIF($4, '')::date, p.ps + p.days, CURRENT_DATE),
               p.ps, p.ps + p.days - 1
          FROM p RETURNING id)SQL",
        {std::to_string(issuerId), std::to_string(year), std::to_string(number), isoDate});
    if (ins.empty()) { *error = "could not create"; return 0; }
    const long long id = ins[0]["id"].as<long long>();

    // The hours line, blank hours at the issuer's rate.
    const std::string duty = str(iss[0], "duty_description");
    const std::string rate = iss[0]["hourly_rate"].is_null() ? "" : iss[0]["hourly_rate"].c_str();
    db_->query(
        "INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, sort_order) "
        "VALUES ($1::int, 'labor', $2, 0, NULLIF($3,'')::numeric, 0, 1)",
        {std::to_string(id), duty.empty() ? "Hours" : duty, rate});

    // The next "k of N" of every plan still running.
    int sort = 2;
    for (const auto& p : openPlans(issuerId, year, number)) {
        const int k = p["next_no"].get<int>(), count = p["installment_count"].get<int>();
        const double total = p["total_amount"].get<double>(), per = p["per_amount"].get<double>();
        const double amt = (k == count) ? round2(total - p["billed"].get<double>()) : per;   // last one = what is left (absorbs rounding)
        db_->query(
            "INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, plan_id, installment_no, sort_order, budget_line_id) "
            "VALUES ($1::int, $2, $3, 1, $4::numeric, $4::numeric, $5::int, $6::int, $7::int, NULLIF($8,'')::int)",
            {std::to_string(id), p["category"].get<std::string>(), p["description"].get<std::string>(),
             money2(amt), std::to_string(p["id"].get<long long>()), std::to_string(k), std::to_string(sort++),
             p["budget_line_id"].is_null() ? std::string() : std::to_string(p["budget_line_id"].get<long long>())});
    }

    // The day rows are the issuer's calendar events, nothing else (mig 712;
    // owner 2026-10-26: "only use gcal events" / "get rid of usual week
    // completely").
    std::string ignored;
    addGames(id, {}, true, &ignored);
    return id;
}

// ─── events off the calendar (mig 531, practices since mig 569) ─────────────
namespace {
// $1 invoice, $2 issuer, $3 period start, $4 period end (club-local dates).
// One row per match OR practice in the period that is the issuer's: a team
// they coach is tagged on it, or its coaching policy names them.  Each row
// carries the issuer's own RSVP (mig 569) — the page prefills ticks from
// RSVP = yes, and an events-sourced issuer's new invoice adds those rows by
// itself.  The policy (kind coaching, matched like Expenses::games:
// category, league label, age band in the title) gives a match
// hours_per_game; a practice — or a match without a policy — keeps the
// calendar's own length.  Times are club-local; an event whose till would
// pass midnight is kept as flat hours (the shifts CHECK wants end > start).
//
// Claimed rows (mig 577): a raw calendar event whose title matches one of
// the issuer's invoice_issuer_event_claims patterns is their work too —
// "anytime it says CASA soccer that is me" — even though it never classifies
// into fh_events.  Those rows key on gcal_event_id instead of fh_event_id,
// and a title that lives on both calendars (soccer + ops) is one row.
const char* kPeriodGamesSql = R"SQL(
    WITH iss AS (
        SELECT i.id, i.person_id FROM invoice_issuers i WHERE i.id = $2::int
    ), pol AS (
        SELECT p.* FROM ref_fee_policies p WHERE p.kind = 'coaching' AND p.is_active
    ), ev AS (
        SELECT e.id AS fh_event_id, NULL::bigint AS gcal_event_id, e.kind, g.starts_at, g.ends_at, e.is_home,
               COALESCE(NULLIF(BTRIM(e.opponent), ''), 'TBD') AS opponent,
               COALESCE(NULLIF(BTRIM(g.summary), ''), 'Practice') AS summary,
               r.response AS rsvp,
               att.status AS attendance,
               (SELECT string_agg(t.name, ' + ' ORDER BY t.board_sort_order NULLS LAST, t.id)
                  FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id WHERE fet.fh_event_id = e.id) AS team_label,
               p.id AS policy_id, p.label AS policy_label, p.hours_per_game, p.coach_issuer_id,
               EXISTS (SELECT 1 FROM fh_event_teams fet
                         JOIN team_coaches tc ON tc.team_id = fet.team_id AND tc.ended_at IS NULL
                         JOIN coaches c ON c.id = tc.coach_id
                        WHERE fet.fh_event_id = e.id AND c.person_id = (SELECT person_id FROM iss)) AS coaches_team,
               -- ticked by itself only when it is what this coach is paid for by default (mig 987/993,
               -- owner: "my coaching should only be mens practice and apsl and liga 1 games … youth
               -- hours go to youth as me coaching youth. it will happen sometimes")
               fh_coach_paid_for((SELECT id FROM iss), e.id, e.kind) AS by_default,
               -- where it was: the calendar's address tells who was sent there
               NULLIF(BTRIM(g.location), '') AS location
          FROM fh_events e
          JOIN gcal_events g ON g.id = e.gcal_event_id AND g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled'
          LEFT JOIN fh_event_rsvps r ON r.fh_event_id = e.id AND r.person_id = (SELECT person_id FROM iss)
          LEFT JOIN fh_event_attendance att ON att.fh_event_id = e.id AND att.person_id = (SELECT person_id FROM iss)
          LEFT JOIN LATERAL (
                SELECT p.* FROM pol p
                 WHERE e.kind = 'match'
                   AND (p.event_category IS NULL OR e.category = p.event_category)
                   AND e.league = ANY (p.event_league_labels)
                   AND (p.age_band IS NULL OR g.summary ~* ('\m' || p.age_band || '\M'))
                 ORDER BY p.sort_order, p.id LIMIT 1) p ON true
         WHERE e.kind IN ('match', 'practice')
           AND (g.starts_at AT TIME ZONE 'America/New_York')::date BETWEEN $3::date AND $4::date
    ), claimed AS (
        SELECT DISTINCT ON (lower(BTRIM(g.summary)), g.starts_at)
               NULL::bigint AS fh_event_id, g.id AS gcal_event_id, 'work'::text AS kind, g.starts_at, g.ends_at,
               NULL::boolean AS is_home, 'TBD'::text AS opponent, BTRIM(g.summary) AS summary,
               NULL::text AS rsvp, NULL::text AS attendance, NULL::text AS team_label,
               NULL::int AS policy_id, NULL::text AS policy_label, NULL::numeric AS hours_per_game,
               NULL::int AS coach_issuer_id, true AS coaches_team, true AS by_default, NULLIF(BTRIM(g.location), '') AS location
          FROM gcal_events g
          JOIN invoice_issuer_event_claims cl
            ON cl.issuer_id = $2::int AND cl.is_active AND g.summary ~* cl.summary_pattern
         WHERE g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled'
           AND (g.starts_at AT TIME ZONE 'America/New_York')::date BETWEEN $3::date AND $4::date
           AND NOT EXISTS (SELECT 1 FROM fh_events e WHERE e.gcal_event_id = g.id)
         ORDER BY lower(BTRIM(g.summary)), g.starts_at,
                  -- the copy a day row or ✗ already points at wins the dedup
                  (EXISTS (SELECT 1 FROM invoice_work_shifts s WHERE s.invoice_id = $1::int AND s.gcal_event_id = g.id)
                   OR EXISTS (SELECT 1 FROM invoice_event_declines d WHERE d.invoice_id = $1::int AND d.gcal_event_id = g.id)) DESC,
                  g.calendar_id, g.id
    ), mine AS (
        SELECT ev.*,
               ROUND(COALESCE(ev.hours_per_game, EXTRACT(EPOCH FROM (ev.ends_at - ev.starts_at)) / 3600.0)::numeric, 2) AS hours,
               (ev.starts_at AT TIME ZONE 'America/New_York')::date AS work_date,
               (ev.starts_at AT TIME ZONE 'America/New_York')::time AS start_at
          FROM (SELECT * FROM ev UNION ALL SELECT * FROM claimed) ev
         WHERE ev.coaches_team OR ev.coach_issuer_id = $2::int
    )
    SELECT m.fh_event_id, m.gcal_event_id, m.kind, m.rsvp, m.attendance, m.work_date::text AS work_date, to_char(m.work_date, 'Dy FMMM/FMDD') AS day_label,
           to_char(m.start_at, 'HH24:MI') AS start_at,
           -- time + interval wraps at midnight, so a crossing shows as end <= start
           CASE WHEN (m.start_at + (m.hours || ' hours')::interval) > m.start_at
                THEN to_char(m.start_at + (m.hours || ' hours')::interval, 'HH24:MI') END AS end_at,
           m.hours, m.opponent, m.is_home, m.team_label, m.policy_id, m.policy_label, m.location, m.by_default,
           (m.coach_issuer_id = $2::int) AS policy_pays,
           (m.starts_at < now()) AS played,
           CASE WHEN m.kind = 'match'
                THEN COALESCE(regexp_replace(m.policy_label, '^Parks & Rec ', ''), m.team_label, 'Game') || CASE WHEN m.is_home THEN ' vs ' ELSE ' at ' END || m.opponent
                ELSE m.summary END AS note,
           EXISTS (SELECT 1 FROM invoice_work_shifts s
                    WHERE s.invoice_id = $1::int
                      AND (s.fh_event_id = m.fh_event_id OR s.gcal_event_id = m.gcal_event_id)) AS added,
           EXISTS (SELECT 1 FROM invoice_event_declines d
                    WHERE d.invoice_id = $1::int
                      AND (d.fh_event_id = m.fh_event_id OR d.gcal_event_id = m.gcal_event_id)) AS declined,
           -- A red the sheet set by itself (mig 1141), not a ✗ the issuer tapped.
           EXISTS (SELECT 1 FROM invoice_event_declines d
                    WHERE d.invoice_id = $1::int AND d.is_auto
                      AND (d.fh_event_id = m.fh_event_id OR d.gcal_event_id = m.gcal_event_id)) AS declined_auto,
           -- A day row typed by hand (or the usual week) that already covers
           -- this time: adding the game too would bill the hours twice.
           EXISTS (SELECT 1 FROM invoice_work_shifts s
                    WHERE s.invoice_id = $1::int AND s.work_date = m.work_date
                      AND NOT (COALESCE(s.fh_event_id = m.fh_event_id, false)
                            OR COALESCE(s.gcal_event_id = m.gcal_event_id, false))
                      AND (s.start_at IS NULL
                           OR (s.start_at < m.start_at + (m.hours || ' hours')::interval AND s.end_at > m.start_at))) AS overlaps
      FROM mine m
     ORDER BY m.starts_at, m.fh_event_id)SQL";
}  // namespace

json Invoice::periodGames(long long invoiceId) {
    auto inv = db_->query("SELECT issuer_id, period_start::text AS ps, period_end::text AS pe FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    json out = json::array();
    if (inv.empty() || inv[0]["ps"].is_null() || inv[0]["pe"].is_null()) return out;
    for (const auto& r : db_->query(kPeriodGamesSql, {std::to_string(invoiceId), inv[0]["issuer_id"].c_str(), str(inv[0], "ps"), str(inv[0], "pe")})) {
        out.push_back({{"fh_event_id", r["fh_event_id"].is_null() ? json(nullptr) : json(r["fh_event_id"].as<long long>())},
                       {"gcal_event_id", r["gcal_event_id"].is_null() ? json(nullptr) : json(r["gcal_event_id"].as<long long>())},
                       {"kind", str(r, "kind")}, {"rsvp", str(r, "rsvp")},
                       {"attendance", str(r, "attendance")},
                       {"date", str(r, "work_date")}, {"day_label", str(r, "day_label")},
                       {"start", str(r, "start_at")}, {"end", str(r, "end_at")}, {"hours", num(r, "hours")},
                       {"opponent", str(r, "opponent")}, {"is_home", r["is_home"].is_null() ? json(nullptr) : json(r["is_home"].as<bool>())},
                       {"team_label", str(r, "team_label")}, {"policy_label", str(r, "policy_label")},
                       {"policy_pays", !r["policy_pays"].is_null() && r["policy_pays"].as<bool>()},
                       {"played", r["played"].as<bool>()}, {"note", str(r, "note")}, {"added", r["added"].as<bool>()},
                       {"declined", r["declined"].as<bool>()}, {"declined_auto", r["declined_auto"].as<bool>()},
                       {"location", str(r, "location")},
                       {"overlaps", r["overlaps"].as<bool>()}, {"by_default", r["by_default"].as<bool>()}});
    }
    return out;
}

int Invoice::addGames(long long invoiceId, const std::vector<long long>& fhEventIds, bool policyOnly, std::string* error) {
    auto inv = db_->query(
        "SELECT v.is_final FROM invoices v WHERE v.id = $1::int",
        {std::to_string(invoiceId)});
    if (inv.empty()) { *error = "no such invoice"; return 0; }
    if (inv[0]["is_final"].as<bool>()) { *error = "this invoice is final — un-tick Final first"; return 0; }
    // What a draft adds by itself (policyOnly, no ids) — owner 2026-10-12:
    // "for youth coaches only check off youth events for them and i can
    // uncheck. then for me check all events and i would uncheck. simple."
    // Every issuer ✓s EVERY calendar row (coaches only ever see their own
    // teams' events), except an explicit RSVP no (it shows ✗ by itself;
    // Anthony's 10/4 U8) and a stored ✗ — unchecking stays unchecked.
    int added = 0;
    for (const auto& g : periodGames(invoiceId)) {
        // An event row keys on its fh_event; a claimed calendar row (mig
        // 577) has none and keys on the gcal event instead.
        const long long fhEventId = g["fh_event_id"].is_number() ? g["fh_event_id"].get<long long>() : 0;
        const long long gcalEventId = g["gcal_event_id"].is_number() ? g["gcal_event_id"].get<long long>() : 0;
        if (g["added"].get<bool>()) continue;
        // Owner 2026-11-06: "don't auto select youth … unless i set going …
        // but leave them there in red so i can flip the ones i went to to
        // green".  Green by itself: an event the pay rules cover, or one the
        // issuer RSVP'd Going to.  Any other event of theirs shows red — a
        // decline the sheet sets itself (is_auto, mig 1141); a later Going
        // turns it green, a ✗ the issuer tapped never changes.
        const bool going = g["rsvp"] == "yes";
        const bool autoRed = g["declined"].get<bool>() && g["declined_auto"].get<bool>();
        const bool autoPick = (!g["declined"].get<bool>() || autoRed) && g["rsvp"] != "no"
                              && (g["by_default"].get<bool>() || going);
        const bool picked = fhEventIds.empty() ? (policyOnly ? autoPick : true)
                                               : (fhEventId > 0 && std::find(fhEventIds.begin(), fhEventIds.end(), fhEventId) != fhEventIds.end());
        if (!picked) {
            if (fhEventIds.empty() && policyOnly && fhEventId > 0 && !g["declined"].get<bool>() && g["rsvp"] != "no")
                db_->query("INSERT INTO invoice_event_declines (invoice_id, fh_event_id, is_auto) VALUES ($1::int, $2::bigint, true) "
                           "ON CONFLICT DO NOTHING", {std::to_string(invoiceId), std::to_string(fhEventId)});
            continue;
        }
        if (autoRed)
            db_->query("DELETE FROM invoice_event_declines WHERE invoice_id = $1::int AND fh_event_id = $2::bigint AND is_auto",
                       {std::to_string(invoiceId), std::to_string(fhEventId)});
        const bool timed = g["end"].is_string() && !g["end"].get<std::string>().empty();
        auto r = db_->query(
            "INSERT INTO invoice_work_shifts (invoice_id, work_date, start_at, end_at, hours, note, fh_event_id, gcal_event_id, cal_end_at) "
            "VALUES ($1::int, $2::date, NULLIF($3,'')::time, NULLIF($4,'')::time, NULLIF($5,'')::numeric, NULLIF($6,''), NULLIF($7,'0')::bigint, NULLIF($8,'0')::bigint, "
            "        CASE WHEN $9::boolean THEN NULLIF($4,'')::time END) "
            "ON CONFLICT DO NOTHING RETURNING id",
            {std::to_string(invoiceId), g["date"].get<std::string>(), timed ? g["start"].get<std::string>() : std::string{},
             timed ? g["end"].get<std::string>() : std::string{}, timed ? std::string{} : money2(g["hours"].get<double>()),
             g["note"].get<std::string>(), std::to_string(fhEventId), std::to_string(gcalEventId),
             // practices + claimed rows end on the calendar's end (mig 1129); games end on policy hours
             g["kind"] != "match" ? "true" : "false"});
        if (!r.empty()) added++;
    }
    if (added > 0) syncLabor(invoiceId);
    return added;
}

bool Invoice::markCalendarEvent(long long invoiceId, long long gcalEventId, const std::string& mark, std::string* error,
                                const std::string& hours) {
    // ✓/✗ on a claimed calendar row (mig 577) — same one-answer contract as
    // markEvent, keyed on the gcal event because no fh_event exists.
    // 'partial' (mig 621) bills the given flat hours, like markEvent's.
    auto inv = db_->query("SELECT is_final FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    if (inv.empty()) { *error = "no such invoice"; return false; }
    if (inv[0]["is_final"].as<bool>()) { *error = "this invoice is final — un-tick Final first"; return false; }
    const std::string inv_ = std::to_string(invoiceId), ev = std::to_string(gcalEventId);
    if (mark == "worked" || mark == "partial") {
        db_->query("DELETE FROM invoice_event_declines WHERE invoice_id = $1::int AND gcal_event_id = $2::bigint", {inv_, ev});
        db_->query("DELETE FROM invoice_work_shifts WHERE invoice_id = $1::int AND gcal_event_id = $2::bigint", {inv_, ev});
        auto g = db_->query(R"SQL(
            SELECT (g.starts_at AT TIME ZONE 'America/New_York')::date::text AS work_date,
                   to_char(g.starts_at AT TIME ZONE 'America/New_York', 'HH24:MI') AS start_at,
                   CASE WHEN g.ends_at > g.starts_at
                         AND (g.ends_at AT TIME ZONE 'America/New_York')::date = (g.starts_at AT TIME ZONE 'America/New_York')::date
                        THEN to_char(g.ends_at AT TIME ZONE 'America/New_York', 'HH24:MI') END AS end_at,
                   ROUND(EXTRACT(EPOCH FROM (g.ends_at - g.starts_at)) / 3600.0, 2) AS hours,
                   BTRIM(g.summary) AS note
              FROM gcal_events g WHERE g.id = $1::bigint AND g.deleted_at IS NULL)SQL", {ev});
        if (g.empty()) { *error = "that calendar event is gone"; return false; }
        const bool timed = !g[0]["end_at"].is_null();
        auto r = db_->query(
            "INSERT INTO invoice_work_shifts (invoice_id, work_date, start_at, end_at, hours, note, gcal_event_id, cal_end_at) "
            "VALUES ($1::int, $2::date, NULLIF($3,'')::time, NULLIF($4,'')::time, NULLIF($5,'')::numeric, NULLIF($6,''), $7::bigint, NULLIF($4,'')::time) "
            "ON CONFLICT DO NOTHING RETURNING id",
            {inv_, str(g[0], "work_date"), timed ? str(g[0], "start_at") : std::string{},
             timed ? str(g[0], "end_at") : std::string{}, timed ? std::string{} : money2(num(g[0], "hours")),
             str(g[0], "note"), ev});
        if (mark == "partial") {
            db_->query("UPDATE invoice_work_shifts SET hours = $3::numeric, start_at = NULL, end_at = NULL, "
                       "       auto_adjusted = false, auto_from_start = NULL, auto_from_end = NULL, auto_from_hours = NULL "
                       " WHERE invoice_id = $1::int AND gcal_event_id = $2::bigint", {inv_, ev, hours});
        }
        if (!r.empty() || mark == "partial") syncLabor(invoiceId);
        return true;
    }
    auto gone = db_->query("DELETE FROM invoice_work_shifts WHERE invoice_id = $1::int AND gcal_event_id = $2::bigint RETURNING id", {inv_, ev});
    if (!gone.empty()) syncLabor(invoiceId);
    if (mark == "no") {
        db_->query("INSERT INTO invoice_event_declines (invoice_id, gcal_event_id) VALUES ($1::int, $2::bigint) ON CONFLICT DO NOTHING", {inv_, ev});
    } else {   // clear
        db_->query("DELETE FROM invoice_event_declines WHERE invoice_id = $1::int AND gcal_event_id = $2::bigint", {inv_, ev});
    }
    return true;
}

bool Invoice::markEvent(long long invoiceId, long long fhEventId, const std::string& mark, std::string* error,
                        const std::string& hours) {
    // One answer per calendar row (owner 2026-10-12: "allow each practice
    // or game to be checked attended or not as coach"): worked = ✓, its
    // hours go on the sheet; no = ✗, off the sheet and remembered; clear =
    // back to unanswered.  'partial' (mig 621) = 🟡 there for part of it:
    // bills like worked, then the day's hours become the given flat value
    // (times come off so the override reads plainly).
    auto inv = db_->query("SELECT is_final FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    if (inv.empty()) { *error = "no such invoice"; return false; }
    if (inv[0]["is_final"].as<bool>()) { *error = "this invoice is final — un-tick Final first"; return false; }
    const std::string inv_ = std::to_string(invoiceId), ev = std::to_string(fhEventId);
    if (mark == "worked" || mark == "partial") {
        db_->query("DELETE FROM invoice_event_declines WHERE invoice_id = $1::int AND fh_event_id = $2::bigint", {inv_, ev});
        // A re-mark replaces the old answer: drop any existing row first so
        // partial → full (and back) always lands on the fresh hours.
        db_->query("DELETE FROM invoice_work_shifts WHERE invoice_id = $1::int AND fh_event_id = $2::bigint", {inv_, ev});
        addGames(invoiceId, {fhEventId}, false, error);
        if (!error->empty()) return false;
        if (mark == "partial") {
            db_->query("UPDATE invoice_work_shifts SET hours = $3::numeric, start_at = NULL, end_at = NULL, "
                       "       auto_adjusted = false, auto_from_start = NULL, auto_from_end = NULL, auto_from_hours = NULL "
                       " WHERE invoice_id = $1::int AND fh_event_id = $2::bigint", {inv_, ev, hours});
            syncLabor(invoiceId);
        }
        return true;
    }
    auto gone = db_->query("DELETE FROM invoice_work_shifts WHERE invoice_id = $1::int AND fh_event_id = $2::bigint RETURNING id", {inv_, ev});
    if (!gone.empty()) syncLabor(invoiceId);
    if (mark == "no") {
        // A tapped ✗ is the issuer's: it replaces a red the sheet set itself.
        db_->query("INSERT INTO invoice_event_declines (invoice_id, fh_event_id, is_auto) VALUES ($1::int, $2::bigint, false) "
                   "ON CONFLICT (invoice_id, fh_event_id) WHERE fh_event_id IS NOT NULL DO UPDATE SET is_auto = false", {inv_, ev});
    } else {   // clear
        db_->query("DELETE FROM invoice_event_declines WHERE invoice_id = $1::int AND fh_event_id = $2::bigint", {inv_, ev});
    }
    return true;
}

bool Invoice::update(long long invoiceId, const json& f, std::string* error) {
    auto cur = db_->query("SELECT issuer_id, invoice_year, invoice_number FROM invoices WHERE id = $1::int", {std::to_string(invoiceId)});
    if (cur.empty()) { *error = "no such invoice"; return false; }
    if (f.contains("date") && f["date"].is_string() && !f["date"].get<std::string>().empty()) {
        db_->query("UPDATE invoices SET invoice_date = $2::date, invoice_year = EXTRACT(YEAR FROM $2::date)::int, updated_at = now() WHERE id = $1::int",
                   {std::to_string(invoiceId), f["date"].get<std::string>()});
    }
    if (hasNum(f, "number")) {
        const int num_ = static_cast<int>(n(f, "number"));
        if (num_ <= 0) { *error = "number must be positive"; return false; }
        auto clash = db_->query(
            "SELECT 1 FROM invoices WHERE issuer_id = $1::int AND invoice_year = (SELECT invoice_year FROM invoices WHERE id = $2::int) "
            "AND invoice_number = $3::int AND id <> $2::int",
            {cur[0]["issuer_id"].c_str(), std::to_string(invoiceId), std::to_string(num_)});
        if (!clash.empty()) { *error = "that number is already used this year"; return false; }
        db_->query(R"SQL(
            UPDATE invoices v
               SET invoice_number = $2::int,
                   period_start = COALESCE(fh_invoice_period_start(v.invoice_year, $2::int), v.period_start),
                   period_end   = COALESCE(fh_invoice_period_start(v.invoice_year, $2::int) + fh_invoice_period_days(v.invoice_year) - 1, v.period_end),
                   invoice_date = COALESCE(fh_invoice_period_start(v.invoice_year, $2::int) + fh_invoice_period_days(v.invoice_year), v.invoice_date),
                   updated_at = now()
             WHERE id = $1::int)SQL", {std::to_string(invoiceId), std::to_string(num_)});
    }
    if (f.contains("is_final") && f["is_final"].is_boolean()) {
        db_->query("UPDATE invoices SET is_final = $2::bool, updated_at = now() WHERE id = $1::int",
                   {std::to_string(invoiceId), f["is_final"].get<bool>() ? "true" : "false"});
        // Back to draft: the days drive the hours line again.
        if (!f["is_final"].get<bool>()) syncLabor(invoiceId);
    }
    if (f.contains("note") && f["note"].is_string()) {
        db_->query("UPDATE invoices SET note = NULLIF($2,''), updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId), f["note"].get<std::string>()});
    }
    if (f.contains("link_url") && f["link_url"].is_string()) {
        db_->query("UPDATE invoices SET link_url = NULLIF(BTRIM($2),''), updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId), f["link_url"].get<std::string>()});
    }
    if (f.contains("period_start") && f["period_start"].is_string() && !f["period_start"].get<std::string>().empty()) {
        db_->query("UPDATE invoices SET period_start = $2::date, updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId), f["period_start"].get<std::string>()});
    }
    if (f.contains("period_end") && f["period_end"].is_string() && !f["period_end"].get<std::string>().empty()) {
        db_->query("UPDATE invoices SET period_end = $2::date, updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId), f["period_end"].get<std::string>()});
    }
    return true;
}

bool Invoice::remove(long long invoiceId) {
    auto r = db_->query("DELETE FROM invoices WHERE id = $1::int RETURNING id", {std::to_string(invoiceId)});
    return !r.empty();
}

long long Invoice::upsertLine(long long invoiceId, long long lineId, const json& f, std::string* error) {
    const std::string category = s(f, "category", "other");
    if (db_->query("SELECT 1 FROM invoice_line_categories WHERE code = $1", {category}).empty()) { *error = "unknown category"; return 0; }
    const std::string description = s(f, "description");
    if (description.empty()) { *error = "description is required"; return 0; }
    const double qty = hasNum(f, "quantity") ? n(f, "quantity") : 1.0;
    const bool hasRate = hasNum(f, "rate");
    const double rate = hasRate ? n(f, "rate") : 0.0;
    const double amount = hasNum(f, "amount") ? n(f, "amount") : round2(qty * rate);
    // What the line counts toward on #finances (mig 490): absent = leave as
    // is on an update, null/0 = none.
    const bool hasBudget = f.contains("budget_line_id");
    const std::string budget = hasBudget && f["budget_line_id"].is_number() && f["budget_line_id"].get<long long>() > 0
                             ? std::to_string(f["budget_line_id"].get<long long>()) : std::string();
    // The line's day on the 📅 calendar (mig 703): absent = leave as is on
    // an update, "" = undated (shows on the window's first day).
    const bool hasDate = f.contains("date") && f["date"].is_string();
    const std::string date = hasDate ? f["date"].get<std::string>() : std::string();
    if (!date.empty() && !isIsoDate(date)) { *error = "date must be YYYY-MM-DD"; return 0; }
    if (lineId > 0) {
        auto r = db_->query(
            "UPDATE invoice_lines SET category = $3, description = $4, quantity = $5::numeric, rate = NULLIF($6,'')::numeric, amount = $7::numeric, "
            "       budget_line_id = CASE WHEN $8::bool THEN NULLIF($9,'')::int ELSE budget_line_id END, "
            "       line_date = CASE WHEN $10::bool THEN NULLIF($11,'')::date ELSE line_date END "
            "WHERE id = $1::int AND invoice_id = $2::int RETURNING id",
            {std::to_string(lineId), std::to_string(invoiceId), category, description, money2(qty), hasRate ? money2(rate) : "", money2(amount),
             hasBudget ? "true" : "false", budget, hasDate ? "true" : "false", date});
        if (r.empty()) { *error = "no such line"; return 0; }
        db_->query("UPDATE invoices SET updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId)});
        return lineId;
    }
    auto r = db_->query(
        "INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, sort_order, budget_line_id, line_date) "
        "VALUES ($1::int, $2, $3, $4::numeric, NULLIF($5,'')::numeric, $6::numeric, "
        "        (SELECT COALESCE(MAX(sort_order), 0) + 1 FROM invoice_lines WHERE invoice_id = $1::int), NULLIF($7,'')::int, NULLIF($8,'')::date) RETURNING id",
        {std::to_string(invoiceId), category, description, money2(qty), hasRate ? money2(rate) : "", money2(amount), budget, date});
    if (r.empty()) { *error = "could not add line"; return 0; }
    db_->query("UPDATE invoices SET updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId)});
    return r[0]["id"].as<long long>();
}

bool Invoice::removeLine(long long lineId) {
    auto r = db_->query("DELETE FROM invoice_lines WHERE id = $1::int RETURNING invoice_id", {std::to_string(lineId)});
    if (r.empty()) return false;
    db_->query("UPDATE invoices SET updated_at = now() WHERE id = $1::int", {r[0]["invoice_id"].c_str()});
    return true;
}

long long Invoice::createPlan(long long issuerId, long long invoiceId, const json& f, std::string* error) {
    const std::string category = s(f, "category", "other");
    if (db_->query("SELECT 1 FROM invoice_line_categories WHERE code = $1", {category}).empty()) { *error = "unknown category"; return 0; }
    const std::string description = s(f, "description");
    if (description.empty()) { *error = "description is required"; return 0; }
    const double total = n(f, "total_amount");
    const int count = static_cast<int>(n(f, "installment_count"));
    if (total <= 0) { *error = "total must be positive"; return 0; }
    if (count <= 0) { *error = "instalments must be at least 1"; return 0; }
    const bool showTotal = f.contains("show_total") && f["show_total"].is_boolean() && f["show_total"].get<bool>();
    const std::string budget = f.contains("budget_line_id") && f["budget_line_id"].is_number() && f["budget_line_id"].get<long long>() > 0
                             ? std::to_string(f["budget_line_id"].get<long long>()) : std::string();
    auto ins = db_->query(
        "INSERT INTO invoice_installment_plans (issuer_id, category, description, total_amount, installment_count, show_total, budget_line_id) "
        "VALUES ($1::int, $2, $3, $4::numeric, $5::int, $6::bool, NULLIF($7,'')::int) RETURNING id",
        {std::to_string(issuerId), category, description, money2(total), std::to_string(count), showTotal ? "true" : "false", budget});
    if (ins.empty()) { *error = "could not create plan"; return 0; }
    const long long planId = ins[0]["id"].as<long long>();
    if (invoiceId > 0 && issuerOf(invoiceId) == issuerId) {
        const double per = round2(total / count);
        const double amt = (count == 1) ? total : per;
        db_->query(
            "INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, plan_id, installment_no, sort_order, budget_line_id) "
            "VALUES ($1::int, $2, $3, 1, $4::numeric, $4::numeric, $5::int, 1, "
            "        (SELECT COALESCE(MAX(sort_order), 0) + 1 FROM invoice_lines WHERE invoice_id = $1::int), NULLIF($6,'')::int)",
            {std::to_string(invoiceId), category, description, money2(amt), std::to_string(planId), budget});
        db_->query("UPDATE invoices SET updated_at = now() WHERE id = $1::int", {std::to_string(invoiceId)});
    }
    return planId;
}

bool Invoice::removePlan(long long planId) {
    // Lines already invoiced keep their text; only the plan (and its future
    // instalments) goes.  plan_id on those lines becomes NULL.
    auto r = db_->query("DELETE FROM invoice_installment_plans WHERE id = $1::int RETURNING id", {std::to_string(planId)});
    return !r.empty();
}

bool Invoice::updateIssuer(long long issuerId, const json& f, std::string* error) {
    auto cur = db_->query("SELECT 1 FROM invoice_issuers WHERE id = $1::int", {std::to_string(issuerId)});
    if (cur.empty()) { *error = "no such issuer"; return false; }
    static const char* textCols[] = {"address", "city_state_zip", "phone", "payable_to", "duty_description", "file_slug"};
    for (const char* col : textCols) {
        if (f.contains(col) && f[col].is_string()) {
            db_->query(std::string("UPDATE invoice_issuers SET ") + col + " = NULLIF($2,''), updated_at = now() WHERE id = $1::int",
                       {std::to_string(issuerId), f[col].get<std::string>()});
        }
    }
    if (f.contains("hourly_rate")) {
        if (hasNum(f, "hourly_rate")) {
            db_->query("UPDATE invoice_issuers SET hourly_rate = $2::numeric, updated_at = now() WHERE id = $1::int",
                       {std::to_string(issuerId), money2(n(f, "hourly_rate"))});
        } else {
            db_->query("UPDATE invoice_issuers SET hourly_rate = NULL, updated_at = now() WHERE id = $1::int", {std::to_string(issuerId)});
        }
    }
    if (f.contains("bills_expenses") && f["bills_expenses"].is_boolean()) {
        db_->query("UPDATE invoice_issuers SET bills_expenses = $2::bool, updated_at = now() WHERE id = $1::int",
                   {std::to_string(issuerId), f["bills_expenses"].get<bool>() ? "true" : "false"});
    }
    return true;
}

