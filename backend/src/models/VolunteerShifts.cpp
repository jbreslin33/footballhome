#include "VolunteerShifts.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

#include "../database/Database.h"

using json = nlohmann::json;

namespace {
VolunteerShifts::Result fail(int status, const std::string& error) {
    VolunteerShifts::Result r; r.ok = false; r.status = status; r.error = error; return r;
}

// 120 → "2 hours", 135 → "2h 15m", 45 → "45 min".
std::string fmtMinutes(int m) {
    if (m <= 0) return "0 min";
    if (m < 60) return std::to_string(m) + " min";
    const int h = m / 60, r = m % 60;
    if (r == 0) return std::to_string(h) + (h == 1 ? " hour" : " hours");
    return std::to_string(h) + "h " + std::to_string(r) + "m";
}

std::string money(double d) {
    char buf[32];
    if (d == static_cast<long long>(d)) std::snprintf(buf, sizeof buf, "$%lld", static_cast<long long>(d));
    else std::snprintf(buf, sizeof buf, "$%.2f", d);
    return buf;
}

// "Mon 4:45–5:45 PM" for a slot.
const char* kSlotLabelSql =
    "to_char(DATE '2024-01-01' + (%1$s.isodow - 1), 'FMDy') || ' ' || "
    "fh_volunteer_hours_text(%1$s.starts_at, (%1$s.starts_at + make_interval(mins => %1$s.minutes))::time)";

std::string slotLabelSql(const std::string& alias) {
    char buf[512];
    std::snprintf(buf, sizeof buf, kSlotLabelSql, alias.c_str());
    return buf;
}
}  // namespace

// ── VolunteerLedger ────────────────────────────────────────────────────────

VolunteerLedger::Policy VolunteerLedger::policyFor(long long personId) {
    Policy p;
    // Their section's policy; anyone else (a youth coach who plays nowhere,
    // a physio) gets the club's newest one (mig 5395).
    auto r = Database::getInstance()->query(
        "WITH pol AS (SELECT vp.* FROM volunteer_policies vp "
        "              WHERE vp.effective_from <= CURRENT_DATE "
        "              ORDER BY (vp.club_section_id IN (SELECT fh_volunteer_sections($1::int))) DESC, "
        "                       vp.effective_from DESC, vp.id DESC LIMIT 1) "
        "SELECT pol.min_weekly_minutes, pol.told_ahead_misses_per_month, pol.review_after_months, "
        "       COALESCE((SELECT dp.monthly_dues_usd FROM dues_policies dp "
        "                  WHERE dp.club_id = pol.club_id "
        "                    AND (dp.club_section_id IS NULL OR dp.club_section_id = pol.club_section_id) "
        "                    AND dp.effective_from <= CURRENT_DATE "
        "                  ORDER BY (dp.club_section_id IS NOT NULL) DESC, dp.effective_from DESC LIMIT 1), 0) AS dues "
        "  FROM pol",
        {std::to_string(personId)});
    if (!r.empty()) {
        p.minWeeklyMinutes  = r[0]["min_weekly_minutes"].as<int>();
        p.missesPerMonth    = r[0]["told_ahead_misses_per_month"].as<int>();
        p.reviewAfterMonths = r[0]["review_after_months"].as<int>();
        p.monthlyDues       = r[0]["dues"].as<double>();
    }
    return p;
}

json VolunteerLedger::months(long long personId, const Policy& policy, int monthsWanted) {
    auto* db = Database::getInstance();
    // One row per Mon–Sun week from started_on (mig 5395) to this week.
    // Slots count in minutes (at least the weekly minimum, or all there
    // were); games count one by one — every game a game job covers.
    auto rows = db->query(R"SQL(
        -- Weeks run to the end of this month, so the rest of it reads
        -- "coming" (on track) instead of "nothing to work".
        WITH m AS (SELECT (date_trunc('month', now() AT TIME ZONE 'America/New_York') + interval '1 month - 1 day')::date AS last_day),
        v AS (SELECT (started_on::timestamp AT TIME ZONE 'America/New_York') AS since,
                     ((m.last_day + 8)::timestamp AT TIME ZONE 'America/New_York') AS until
                FROM club_volunteers, m WHERE person_id = $1::int),
        w AS (SELECT gs::date AS monday
                FROM v, m, generate_series(date_trunc('week', v.since AT TIME ZONE 'America/New_York'),
                                           date_trunc('week', (m.last_day - 3)::timestamp),
                                           interval '1 week') gs),
        o AS (SELECT o.* FROM v, fh_volunteer_duties($1::int, v.since, v.until) o)
        SELECT to_char(w.monday, 'YYYY-MM-DD') AS monday,
               to_char(w.monday, 'Mon FMDD')   AS label,
               -- a week belongs to the month its Thursday is in
               to_char(w.monday + 3, 'YYYY-MM')  AS month_key,
               to_char(w.monday + 3, 'FMMonth')  AS month_name,
               COALESCE(sum(o.minutes) FILTER (WHERE o.kind = 'slot'), 0)::int                          AS avail,
               COALESCE(sum(o.minutes) FILTER (WHERE o.kind = 'slot' AND o.attended), 0)::int           AS done,
               count(o.day) FILTER (WHERE o.kind = 'game')                                              AS games,
               count(o.day) FILTER (WHERE o.kind = 'game' AND COALESCE(o.attended, false))              AS games_done,
               count(o.day) FILTER (WHERE o.first_start > now())                  AS upcoming,
               count(o.day) FILTER (WHERE o.first_start <= now() AND NOT COALESCE(o.attended, false)
                                      AND NOT COALESCE(o.told_ahead, false) AND NOT COALESCE(o.marked, false)) AS unmarked,
               count(o.day) FILTER (WHERE o.first_start <= now() AND NOT COALESCE(o.attended, false)
                                      AND NOT COALESCE(o.told_ahead, false) AND COALESCE(o.absent, false)) AS noshow,
               count(o.day) FILTER (WHERE NOT COALESCE(o.attended, false) AND COALESCE(o.told_ahead, false)) AS told
          FROM w LEFT JOIN o ON o.day >= w.monday AND o.day < w.monday + 7
         GROUP BY w.monday
         ORDER BY w.monday
    )SQL", {std::to_string(personId)});

    struct Month { std::string key, name; json weeks = json::array(); int misses = 0, noshows = 0, open = 0, unmarked = 0, counted = 0; };
    std::vector<Month> list;
    for (const auto& r : rows) {
        const std::string key = r["month_key"].c_str();
        if (list.empty() || list.back().key != key) { Month m; m.key = key; m.name = r["month_name"].c_str(); list.push_back(std::move(m)); }
        Month& m = list.back();
        const int avail = r["avail"].as<int>(), done = r["done"].as<int>();
        const int games = r["games"].as<int>(), gamesDone = r["games_done"].as<int>();
        const int need = std::min(policy.minWeeklyMinutes, avail);
        std::string st;
        if (avail == 0 && games == 0)           st = "off";
        else if (done >= need && gamesDone >= games) st = "met";
        else if (r["upcoming"].as<int>() > 0)   st = "coming";
        else if (r["noshow"].as<int>() > 0)     st = "noshow";
        else if (r["unmarked"].as<int>() > 0)   st = "unmarked";
        else if (r["told"].as<int>() > 0)       st = "told";
        else                                    st = "short";
        if (st != "off") m.counted++;
        if (st == "told" || st == "short") m.misses++;
        if (st == "noshow") m.noshows++;
        if (st == "coming") m.open++;
        if (st == "unmarked") m.unmarked++;
        // "2 hours" / "1 of 1 games" / "2 hours · 1 of 1 games" — the
        // week line's {done} of {need}.
        std::string doneTxt, needTxt;
        if (avail > 0) { doneTxt = fmtMinutes(done); needTxt = fmtMinutes(need); }
        if (games > 0) {
            if (!doneTxt.empty()) { doneTxt += " · "; needTxt += " · "; }
            doneTxt += std::to_string(gamesDone) + (gamesDone == 1 ? " game" : " games");
            needTxt += std::to_string(games) + (games == 1 ? " game" : " games");
        }
        if (doneTxt.empty()) { doneTxt = fmtMinutes(0); needTxt = fmtMinutes(0); }
        m.weeks.push_back({{"monday", r["monday"].c_str()}, {"date", r["label"].c_str()}, {"status", st},
                           {"done", doneTxt}, {"need", needTxt}});
    }

    json out = json::array();
    int missStreak = 0;   // months running (oldest → newest) that used a miss
    std::vector<int> streakAt(list.size(), 0);
    for (size_t i = 0; i < list.size(); ++i) {
        missStreak = list[i].misses > 0 ? missStreak + 1 : 0;
        streakAt[i] = missStreak;
    }
    for (size_t k = list.size(); k-- > 0 && static_cast<int>(out.size()) < monthsWanted;) {
        const Month& m = list[k];
        std::string st, why;
        json flags = json::array();
        if (m.noshows > 0) { st = "billed"; why = "noshow"; flags.push_back({{"kind", "noshow"}}); }
        else if (m.misses > policy.missesPerMonth) { st = "billed"; why = "misses"; }
        else if (m.unmarked > 0) st = "pending";
        else if (m.open > 0) st = "open";
        else if (m.counted > 0) st = "waived";
        else st = "none";
        if (streakAt[k] >= policy.reviewAfterMonths) flags.push_back({{"kind", "pattern"}, {"n", streakAt[k]}});
        out.push_back({{"month", m.key}, {"name", m.name}, {"status", st}, {"why", why}, {"misses", m.misses},
                       {"dues", money(policy.monthlyDues)}, {"weeks", m.weeks}, {"flags", flags}});
    }
    return out;
}

// ── VolunteerShifts ────────────────────────────────────────────────────────

json VolunteerShifts::pickSlots(long long requestId) {
    json slots = json::array();
    int total = 0;
    std::string label;
    for (const auto& r : Database::getInstance()->query(
             "SELECT s.isodow, to_char(s.starts_at, 'HH24:MI') AS starts_at, s.minutes, COALESCE(s.teams, '') AS teams, "
             + slotLabelSql("s") + " AS label "
             "  FROM volunteer_request_slots s WHERE s.request_id = $1::int ORDER BY s.isodow, s.starts_at",
             {std::to_string(requestId)})) {
        slots.push_back({{"isodow", r["isodow"].as<int>()}, {"starts_at", r["starts_at"].c_str()},
                         {"minutes", r["minutes"].as<int>()}, {"teams", r["teams"].c_str()}, {"label", r["label"].c_str()}});
        total += r["minutes"].as<int>();
        if (!label.empty()) label += ", ";
        label += r["label"].c_str();
    }
    return {{"slots", slots}, {"total_minutes", total}, {"total", fmtMinutes(total)}, {"label", label}};
}

json VolunteerShifts::mine(long long personId) {
    auto* db = Database::getInstance();
    const std::string pid = std::to_string(personId);
    const VolunteerLedger::Policy pol = VolunteerLedger::policyFor(personId);
    json out = {{"offer", false}, {"slots", json::array()}, {"pick", nullptr},
                {"policy", {{"min_minutes", pol.minWeeklyMinutes}, {"min", fmtMinutes(pol.minWeeklyMinutes)},
                            {"dues", money(pol.monthlyDues)}, {"misses_per_month", pol.missesPerMonth}}}};

    auto offer = db->query("SELECT fh_volunteer_offer($1::int) AS ok", {pid});
    out["offer"] = !offer.empty() && offer[0]["ok"].as<bool>();

    auto pick = db->query(
        "SELECT r.id, r.status, r.shift_id, fh_volunteer_shift_label(r.shift_id) AS shift "
        "  FROM volunteer_requests r "
        " WHERE r.person_id = $1::int AND r.status IN ('pending', 'approved') "
        " ORDER BY r.id DESC LIMIT 1", {pid});
    if (!pick.empty()) {
        const long long rid = pick[0]["id"].as<long long>();
        json p = pickSlots(rid);
        p["id"] = rid;
        p["status"] = pick[0]["status"].c_str();
        // An old one-evening pick (mig 1222) has no slots — its label stands in.
        if (p["slots"].empty() && !pick[0]["shift"].is_null()) p["label"] = pick[0]["shift"].c_str();
        p["shift"] = p["label"];
        if (p["status"] == "approved") p["ledger"] = VolunteerLedger::months(personId, pol, 2);
        out["pick"] = p;
    }

    // 🙋 A volunteer by job (mig 5395) — no #my pick of their own: their
    // jobs and this month / last month.
    out["job"] = nullptr;
    if (pick.empty()) {
        auto vol = db->query("SELECT 1 FROM club_volunteers WHERE person_id = $1::int", {pid});
        if (!vol.empty()) {
            json jobs = jobsOf(personId);
            std::string label;
            for (const auto& j : jobs) { if (!label.empty()) label += ", "; label += j["label"].get<std::string>(); }
            const std::string slots = slotsLabel(personId);
            out["job"] = {{"jobs", jobs}, {"label", label}, {"slots", slots},
                          {"ledger", VolunteerLedger::months(personId, pol, 2)}};
        }
    }

    if (out["offer"].get<bool>() || !pick.empty()) {
        for (const auto& r : db->query(
                 "SELECT o.helps_section_id, o.isodow, to_char(o.starts_at, 'HH24:MI') AS starts_at, o.minutes, "
                 "       COALESCE(o.teams, '') AS teams, " + slotLabelSql("o") + " AS label, "
                 "       to_char(DATE '2024-01-01' + (o.isodow - 1), 'FMDay') AS day "
                 "  FROM fh_volunteer_slot_options($1::int) o", {pid}))
            out["slots"].push_back({{"isodow", r["isodow"].as<int>()}, {"starts_at", r["starts_at"].c_str()},
                                    {"minutes", r["minutes"].as<int>()}, {"teams", r["teams"].c_str()},
                                    {"label", r["label"].c_str()}, {"day", r["day"].c_str()}});
    }
    return out;
}

VolunteerShifts::Result VolunteerShifts::pick(long long personId, const json& slots, bool agreed) {
    if (!agreed) return fail(400, "Tick that you understand the commitment first.");
    if (!slots.is_array() || slots.empty()) return fail(400, "Pick at least one slot.");
    auto* db = Database::getInstance();
    const std::string pid = std::to_string(personId);
    auto ok = db->query(
        "SELECT fh_volunteer_offer($1::int) AS offer, "
        "       EXISTS (SELECT 1 FROM volunteer_requests r WHERE r.person_id = $1::int AND r.status = 'approved') AS approved",
        {pid});
    if (ok[0]["approved"].as<bool>()) return fail(409, "You're already a club volunteer — reply to the club to change your slots.");
    if (!ok[0]["offer"].as<bool>()) return fail(409, "Volunteering is offered when dues are owed.");

    // Every pick must be a slot on offer; the total must reach the minimum.
    std::map<std::pair<int, std::string>, std::pair<int, std::string>> offered;   // (dow, "HH:MM") → (minutes, teams)
    long long helps = 0;
    for (const auto& r : db->query(
             "SELECT helps_section_id, isodow, to_char(starts_at, 'HH24:MI') AS st, minutes, COALESCE(teams, '') AS teams "
             "  FROM fh_volunteer_slot_options($1::int)", {pid})) {
        offered[{r["isodow"].as<int>(), r["st"].c_str()}] = {r["minutes"].as<int>(), r["teams"].c_str()};
        helps = r["helps_section_id"].as<long long>();
    }
    std::set<std::pair<int, std::string>> chosen;
    int total = 0;
    for (const auto& s : slots) {
        if (!s.is_object() || !s.contains("isodow") || !s.contains("starts_at")) return fail(400, "Bad slot.");
        const auto key = std::make_pair(s["isodow"].get<int>(), s["starts_at"].get<std::string>());
        auto it = offered.find(key);
        if (it == offered.end()) return fail(400, "One of those slots isn't on the calendar any more — refresh and pick again.");
        if (chosen.insert(key).second) total += it->second.first;
    }
    const VolunteerLedger::Policy pol = VolunteerLedger::policyFor(personId);
    if (total < pol.minWeeklyMinutes) return fail(400, "Pick at least " + fmtMinutes(pol.minWeeklyMinutes) + " a week.");

    auto tx = db->beginTransaction();
    tx->exec_params("UPDATE volunteer_requests SET status = 'withdrawn', decided_at = now() "
                    " WHERE person_id = $1 AND status = 'pending'", personId);
    auto ins = tx->exec_params("INSERT INTO volunteer_requests (person_id, agreed_at, helps_section_id) VALUES ($1, now(), $2) RETURNING id",
                               personId, helps);
    const long long rid = ins[0]["id"].as<long long>();
    for (const auto& k : chosen) {
        const auto& v = offered[k];
        tx->exec_params("INSERT INTO volunteer_request_slots (request_id, isodow, starts_at, minutes, teams) VALUES ($1, $2, $3::time, $4, $5)",
                        rid, k.first, k.second, v.first, v.second);
    }
    db->commit(tx);
    Result r; r.body = mine(personId); return r;
}

VolunteerShifts::Result VolunteerShifts::withdraw(long long personId) {
    auto* db = Database::getInstance();
    db->query("UPDATE volunteer_requests SET status = 'withdrawn', decided_at = now() "
              " WHERE person_id = $1::int AND status = 'pending'", {std::to_string(personId)});
    Result r; r.body = mine(personId); return r;
}

json VolunteerShifts::pending() {
    json out = json::array();
    for (const auto& r : Database::getInstance()->query(R"SQL(
            SELECT r.id, r.person_id, TRIM(COALESCE(p.first_name,'') || ' ' || COALESCE(p.last_name,'')) AS name,
                   fh_volunteer_shift_label(r.shift_id) AS shift,
                   COALESCE(fh_dues_balance_usd(r.person_id), 0)::numeric(10,2)::text AS owed,
                   to_char(r.created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS created_at
              FROM volunteer_requests r
              JOIN persons p ON p.id = r.person_id
             WHERE r.status = 'pending'
             ORDER BY r.created_at)SQL")) {
        const long long rid = r["id"].as<long long>();
        json s = pickSlots(rid);
        const std::string label = s["slots"].empty() ? std::string(r["shift"].is_null() ? "" : r["shift"].c_str())
                                                     : s["label"].get<std::string>();
        out.push_back({{"id", rid}, {"person_id", r["person_id"].as<long long>()},
                       {"name", r["name"].c_str()}, {"shift", label}, {"total", s["total"]},
                       {"owed", std::atof(r["owed"].c_str())}, {"created_at", r["created_at"].c_str()}});
    }
    return out;
}

json VolunteerShifts::jobsOf(long long personId) {
    json out = json::array();
    for (const auto& r : Database::getInstance()->query(
             "SELECT j.code, j.label, j.covers FROM club_volunteer_jobs cj JOIN volunteer_jobs j ON j.id = cj.job_id "
             " WHERE cj.person_id = $1::int ORDER BY j.sort_order, j.id", {std::to_string(personId)}))
        out.push_back({{"code", r["code"].c_str()}, {"label", r["label"].c_str()}, {"covers", r["covers"].c_str()}});
    return out;
}

// "Mon 4:45–5:45 PM, Mon 5:45–7:00 PM" (their #my pick) or "Fri 4:00 ·
// 4:30 · 5:45 PM" (🟢 sessions on 📋 Coach schedule).
std::string VolunteerShifts::slotsLabel(long long personId) {
    auto* db = Database::getInstance();
    const std::string pid = std::to_string(personId);
    auto req = db->query(
        "SELECT cv.request_id FROM club_volunteers cv JOIN volunteer_requests r ON r.id = cv.request_id AND r.status = 'approved' "
        " WHERE cv.person_id = $1::int", {pid});
    if (!req.empty() && !req[0][0].is_null()) {
        json s = pickSlots(req[0][0].as<long long>());
        if (!s["slots"].empty()) return s["label"].get<std::string>();
    }
    auto ses = db->query(R"SQL(
        SELECT string_agg(d.txt, ', ' ORDER BY d.isodow) AS label
          FROM (SELECT x.isodow,
                       to_char(DATE '2024-01-01' + (x.isodow - 1), 'FMDy') || ' ' ||
                       string_agg(to_char(x.starts_at, 'FMHH12:MI'), ' · ' ORDER BY x.starts_at) AS txt
                  FROM coaches c
                  JOIN coach_session_plans pl ON pl.coach_id = c.id
                  JOIN coach_sessions x ON x.coach_id = c.id
                 WHERE c.person_id = $1::int
                 GROUP BY x.isodow) d)SQL", {pid});
    if (!ses.empty() && !ses[0][0].is_null()) return ses[0][0].c_str();
    return "";
}

json VolunteerShifts::ledger() {
    json out = json::array();
    for (const auto& r : Database::getInstance()->query(R"SQL(
            SELECT cv.person_id, TRIM(COALESCE(p.first_name,'') || ' ' || COALESCE(p.last_name,'')) AS name,
                   to_char(cv.started_on, 'YYYY-MM-DD') AS since,
                   COALESCE(fh_dues_balance_usd(cv.person_id), 0)::numeric(10,2)::text AS owed
              FROM club_volunteers cv
              JOIN persons p ON p.id = cv.person_id
             ORDER BY p.last_name, p.first_name)SQL")) {
        const long long pid = r["person_id"].as<long long>();
        const VolunteerLedger::Policy pol = VolunteerLedger::policyFor(pid);
        json jobs = jobsOf(pid);
        std::string label;
        bool slotJob = false;
        for (const auto& j : jobs) {
            if (!label.empty()) label += ", ";
            label += j["label"].get<std::string>();
            if (j["covers"] == "slots") slotJob = true;
        }
        const std::string slots = slotJob ? slotsLabel(pid) : std::string();
        json warn = json::array();
        if (jobs.empty()) warn.push_back("no_job");
        else if (slotJob && slots.empty()) warn.push_back("no_slots");
        out.push_back({{"id", pid}, {"person_id", pid}, {"name", r["name"].c_str()}, {"since", r["since"].c_str()},
                       {"jobs", jobs}, {"jobs_label", label}, {"slots", slots}, {"warn", warn},
                       {"owed", std::atof(r["owed"].c_str())},
                       {"months", VolunteerLedger::months(pid, pol, std::max(2, pol.reviewAfterMonths))}});
    }
    return out;
}

// 📋 His slots on his calendar: assistant coach on the helped section's
// teams, a practices-only schedule of his days AND slots (mig 1461) — he
// sees only the practices starting on his slots.  A coach who already
// coaches there keeps what he had (every practice, or his own days).
void VolunteerShifts::assignCoachSlots(pqxx::work& tx, long long personId, long long requestId) {
    auto req = tx.exec_params("SELECT helps_section_id FROM volunteer_requests WHERE id = $1", requestId);
    if (req.empty() || req[0][0].is_null()) return;
    const long long sectionId = req[0][0].as<long long>();
    auto coach = tx.exec_params(
        "INSERT INTO coaches (person_id) VALUES ($1) ON CONFLICT (person_id) DO UPDATE SET person_id = EXCLUDED.person_id "
        "RETURNING id", personId);
    const long long coachId = coach[0]["id"].as<long long>();
    auto had = tx.exec_params(
        "SELECT EXISTS (SELECT 1 FROM team_coaches tc JOIN teams t ON t.id = tc.team_id "
        "                WHERE tc.coach_id = $1 AND tc.ended_at IS NULL AND t.club_section_id = $2) AS coaching, "
        "       EXISTS (SELECT 1 FROM coach_schedules s WHERE s.coach_id = $1 AND s.club_section_id = $2) AS scheduled",
        coachId, sectionId);
    const bool coaching = had[0]["coaching"].as<bool>(), scheduled = had[0]["scheduled"].as<bool>();
    tx.exec_params(
        "INSERT INTO team_coaches (team_id, coach_id, coach_role_id) "
        "SELECT t.id, $1, (SELECT id FROM coach_roles WHERE name = 'assistant') "
        "  FROM teams t "
        " WHERE t.is_active AND t.club_section_id = $2 "
        "   AND NOT EXISTS (SELECT 1 FROM team_coaches tc WHERE tc.team_id = t.id AND tc.coach_id = $1 AND tc.ended_at IS NULL)",
        coachId, sectionId);
    if (coaching && !scheduled) return;   // every practice already (mig 955)
    auto sched = tx.exec_params(
        "INSERT INTO coach_schedules (coach_id, club_section_id, practices_only) VALUES ($1, $2, true) "
        "ON CONFLICT (coach_id, club_section_id) DO UPDATE SET coach_id = EXCLUDED.coach_id RETURNING id",
        coachId, sectionId);
    const long long schedId = sched[0]["id"].as<long long>();
    tx.exec_params(
        "INSERT INTO coach_schedule_days (coach_schedule_id, isodow) "
        "SELECT DISTINCT $1::int, s.isodow FROM volunteer_request_slots s WHERE s.request_id = $2 ON CONFLICT DO NOTHING",
        schedId, requestId);
    // Slots only on a schedule that is his volunteering alone — a real
    // coach's own days must not shrink to his slots.
    if (!scheduled)
        tx.exec_params(
            "INSERT INTO coach_schedule_slots (coach_schedule_id, isodow, starts_at) "
            "SELECT $1::int, s.isodow, s.starts_at FROM volunteer_request_slots s WHERE s.request_id = $2 ON CONFLICT DO NOTHING",
            schedId, requestId);
}

// 🛑 End: a volunteering-only schedule (it has slot rows) and its team rows go.
void VolunteerShifts::removeCoachSlots(pqxx::work& tx, long long personId, long long requestId) {
    auto req = tx.exec_params("SELECT helps_section_id FROM volunteer_requests WHERE id = $1", requestId);
    if (req.empty() || req[0][0].is_null()) return;
    const long long sectionId = req[0][0].as<long long>();
    auto sched = tx.exec_params(
        "SELECT s.id, s.coach_id FROM coach_schedules s JOIN coaches c ON c.id = s.coach_id "
        " WHERE c.person_id = $1 AND s.club_section_id = $2 "
        "   AND EXISTS (SELECT 1 FROM coach_schedule_slots x WHERE x.coach_schedule_id = s.id)",
        personId, sectionId);
    if (sched.empty()) return;
    const long long coachId = sched[0]["coach_id"].as<long long>();
    tx.exec_params(
        "UPDATE team_coaches tc SET ended_at = now() FROM teams t "
        " WHERE t.id = tc.team_id AND tc.coach_id = $1 AND tc.ended_at IS NULL AND t.club_section_id = $2",
        coachId, sectionId);
    tx.exec_params("DELETE FROM coach_schedules WHERE id = $1", sched[0]["id"].as<long long>());
}

VolunteerShifts::Result VolunteerShifts::decide(long long requestId, const std::string& decision, long long userId) {
    if (requestId <= 0 || (decision != "approve" && decision != "deny" && decision != "end"))
        return fail(400, "decision must be approve, deny or end");
    auto* db = Database::getInstance();
    auto tx = db->beginTransaction();
    if (decision == "end") {
        auto d = tx->exec_params(
            "SELECT person_id FROM volunteer_requests WHERE id = $1 AND status = 'approved'", requestId);
        if (d.empty()) { db->rollback(tx); return fail(409, "Not an active volunteer."); }
        end(*tx, d[0]["person_id"].as<long long>());
        db->commit(tx);
        Result r; r.body = {{"status", "ended"}}; return r;
    }
    auto d = tx->exec_params(
        "UPDATE volunteer_requests SET status = $2, decided_by_user_id = NULLIF($3, 0), decided_at = now() "
        " WHERE id = $1 AND status = 'pending' "
        " RETURNING person_id, shift_id",
        requestId, decision == "approve" ? "approved" : "denied", userId);
    if (d.empty()) { db->rollback(tx); return fail(409, "Already decided."); }
    // Approve (mig 1461 → 5395): coach for his slots, and a volunteer like
    // everyone else — club_volunteers + the slot job of the section he helps
    // (Youth coach).  His balance is LeagueApps'; the ledger starts today.
    if (decision == "approve") {
        const long long personId = d[0]["person_id"].as<long long>();
        assignCoachSlots(*tx, personId, requestId);
        tx->exec_params(
            "INSERT INTO club_volunteers (person_id, started_on, request_id) "
            "VALUES ($1, (now() AT TIME ZONE 'America/New_York')::date, $2) "
            "ON CONFLICT (person_id) DO UPDATE SET request_id = EXCLUDED.request_id",
            personId, requestId);
        tx->exec_params(
            "INSERT INTO club_volunteer_jobs (person_id, job_id) "
            "SELECT $1, j.id FROM volunteer_requests r "
            "  JOIN volunteer_jobs j ON j.covers = 'slots' AND j.is_active AND j.club_section_id = r.helps_section_id "
            " WHERE r.id = $2 ORDER BY j.sort_order LIMIT 1 "
            "ON CONFLICT DO NOTHING", personId, requestId);
    }
    db->commit(tx);
    Result r; r.body = {{"status", decision == "approve" ? "approved" : "denied"}}; return r;
}

void VolunteerShifts::end(pqxx::work& tx, long long personId) {
    auto req = tx.exec_params(
        "UPDATE volunteer_requests SET status = 'ended', ended_at = now() "
        " WHERE person_id = $1 AND status = 'approved' RETURNING id", personId);
    for (const auto& r : req) removeCoachSlots(tx, personId, r["id"].as<long long>());
    tx.exec_params("DELETE FROM club_volunteers WHERE person_id = $1", personId);
}
