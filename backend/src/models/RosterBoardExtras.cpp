#include <set>
#include "RosterBoardExtras.h"

#include <functional>
#include <iostream>
#include <unordered_map>

#include "../database/Database.h"

void RosterBoardExtras::attach(nlohmann::json& body, const char* logTag) {
    // (⭐ standing invites per team retired mig 1450: a call-down is the
    // card's 👁 SEES pill now, read from person_team_sees.)
    try {
        auto* db = Database::getInstance();
        // Call-up-gated teams (mig 605): roster rows grant no games
        // there, so the 👀 Sees games pill counts only the ⭐
        // standing invites for these columns.
        nlohmann::json gated = nlohmann::json::array();
        for (const auto& r : db->query(
            "SELECT t.id FROM teams t WHERE t.is_active AND fh_team_callup_only(t.id)"))
            gated.push_back(r["id"].as<long long>());
        body["callupOnlyTeams"] = std::move(gated);
        // Teams whose official roster is pulled ONLINE: On Roster is
        // granted by the pull there, never typed (2026-10-21).
        nlohmann::json online = nlohmann::json::array();
        for (const auto& r : db->query(
            "SELECT DISTINCT team_id FROM official_roster_sources "
            " WHERE is_active AND system IN ('teampass', 'google_sheet')"))
            online.push_back(r["team_id"].as<long long>());
        body["onlineRosterTeams"] = std::move(online);
    } catch (const std::exception& e) {
        std::cerr << "[" << logTag << "] auto-invites attach failed: " << e.what() << std::endl;
    }
    // 🌐 The league's OWN roster per team (official_roster_names, mig
    // 620) — the board's Roster pill mirrors the actual league list.
    try {
        auto* db = Database::getInstance();
        nlohmann::json official = nlohmann::json::object();
        for (const auto& r : db->query(
            // LEFT JOIN: a source with no pull yet (mig 622 seeded the
            // Reserves row empty) still gets its pill — Roster (0) —
            // so the board's auto-pull can give it its first names.
            "SELECT s.team_id, s.league_label, s.system, n.full_name, n.person_id, "
            "       n.person_id IS NOT NULL AND NOT fh_in_leagueapps(n.person_id) AS cut, "
            "       (SELECT to_char(max(q.requested_at) AT TIME ZONE 'America/New_York', 'Mon FMDD') "
            "          FROM league_move_requests q "
            "         WHERE q.source_id = s.id AND q.person_id = n.person_id AND q.move = 'drop') AS drop_asked, "
            "       to_char(max(n.pulled_at) OVER (PARTITION BY s.id) AT TIME ZONE 'America/New_York', 'Mon FMDD, FMHH12:MI am') AS pulled_label "
            "  FROM official_roster_sources s "
            "  LEFT JOIN official_roster_names n ON n.source_id = s.id "
            " WHERE s.is_active ORDER BY s.team_id, n.sort_order")) {
            const std::string tid = r["team_id"].c_str();
            if (!official.contains(tid))
                official[tid] = {{"league", r["league_label"].is_null() ? "" : r["league_label"].c_str()},
                                 {"pulledAt", r["pulled_label"].is_null() ? "" : r["pulled_label"].c_str()},
                                 // Which kind of source: teampass / google_sheet
                                 // re-pull online on every board load; club_file
                                 // is an upload with nothing to fetch.
                                 {"system", r["system"].is_null() ? "" : r["system"].c_str()},
                                 {"names", nlohmann::json::array()},
                                 // parallel to names: the FH person the
                                 // match trigger found (null = league-only)
                                 {"personIds", nlohmann::json::array()},
                                 // parallel: on the list with no live LA
                                 // membership = cut, still owed a drop (mig 807)
                                 {"cut", nlohmann::json::array()},
                                 // parallel: when the league was last asked
                                 // to drop him (league_move_requests, mig 861)
                                 {"dropAsked", nlohmann::json::array()}};
            if (!r["full_name"].is_null()) {
                official[tid]["names"].push_back(r["full_name"].c_str());
                official[tid]["personIds"].push_back(r["person_id"].is_null() ? nlohmann::json(nullptr)
                                                                              : nlohmann::json(r["person_id"].as<long long>()));
                official[tid]["cut"].push_back(!r["cut"].is_null() && r["cut"].as<bool>());
                official[tid]["dropAsked"].push_back(r["drop_asked"].is_null() ? nlohmann::json(nullptr)
                                                                              : nlohmann::json(r["drop_asked"].c_str()));
            }
        }
        body["officialRosters"] = std::move(official);
        // League eligibility rules between those lists (mig 820): per team,
        // {requires: [teamId…], excludes: [teamId…]} — the board checks the
        // lists above against each other and flags ⚠ INELIGIBLE.
        nlohmann::json rules = nlohmann::json::object();
        for (const auto& r : db->query("SELECT team_id, other_team_id, rule FROM roster_team_rules ORDER BY 1, 2")) {
            const std::string tid = r["team_id"].c_str();
            if (!rules.contains(tid)) rules[tid] = {{"requires", nlohmann::json::array()}, {"excludes", nlohmann::json::array()}};
            rules[tid][r["rule"].c_str()].push_back(r["other_team_id"].as<long long>());
        }
        body["rosterRules"] = std::move(rules);
        // Shirt numbers (2026-10-29, owner: "they can be replaced with their
        // jersey numbers") — the #kit board's numbers (person_uniform_numbers,
        // one pool per uniform set): per team, {personId: "7"}.  The card
        // shows #7 (or a bare # to fill in), edited through PUT /api/kit/number.
        nlohmann::json kit = nlohmann::json::object();
        for (const auto& r : db->query(
            "SELECT tp.team_id, tp.person_id, n.jersey_number FROM team_persons tp "
            "  JOIN person_uniform_numbers n ON n.uniform_set_id = team_uniform_set_id(tp.team_id) AND n.person_id = tp.person_id "
            " WHERE tp.removed_at IS NULL")) {
            kit[r["team_id"].c_str()][r["person_id"].c_str()] = r["jersey_number"].c_str();
        }
        body["kitNumbers"] = std::move(kit);
    } catch (const std::exception& e) {
        std::cerr << "[" << logTag << "] official names attach failed: " << e.what() << std::endl;
    }
    // 🏦 A bank payment LeagueApps recorded but hasn't applied yet (mig
    // 690) comes off the board's balance too — LA's raw
    // outstandingBalance still counts it as owed until it settles.
    // pendingBankUsd rides along so the card can say why.
    try {
        auto* db = Database::getInstance();
        std::unordered_map<long long, double> pending;
        for (const auto& r : db->query(
            "SELECT m.la_registration_id, SUM(fh_membership_pending_bank_usd(m.id))::float8 AS usd "
            "  FROM person_la_memberships m "
            " WHERE m.ended_at IS NULL AND m.la_registration_id IS NOT NULL "
            "   AND fh_membership_pending_bank_usd(m.id) > 0 "
            " GROUP BY m.la_registration_id"))
            pending[r["la_registration_id"].as<long long>()] = r["usd"].as<double>();
        if (!pending.empty()) {
            std::function<void(nlohmann::json&)> walk = [&](nlohmann::json& j) {
                if (j.is_array()) { for (auto& e : j) walk(e); return; }
                if (!j.is_object()) return;
                const auto reg = j.find("registrationId");
                const auto bal = j.find("outstandingBalance");
                if (reg != j.end() && bal != j.end() && bal->is_number()) {
                    long long id = 0;
                    if (reg->is_number_integer()) id = reg->get<long long>();
                    else if (reg->is_string()) { try { id = std::stoll(reg->get<std::string>()); } catch (...) {} }
                    if (const auto it = pending.find(id); it != pending.end()) {
                        const double raw = bal->get<double>();
                        j["outstandingBalance"] = raw > it->second ? raw - it->second : 0.0;
                        j["pendingBankUsd"] = it->second;
                    }
                    return;
                }
                for (auto& [k, v] : j.items()) walk(v);
            };
            walk(body);
        }
    } catch (const std::exception& e) {
        std::cerr << "[" << logTag << "] pending bank attach failed: " << e.what() << std::endl;
    }

    // 🙋 volunteerOffer (mig 1222/1231): "Monday, Wednesday or Friday 5–7
    // PM, …" on every player row (personId) who could volunteer instead of
    // paying — the 💸 PAY text's {volunteer} line, as on #payments.  Rows
    // without an offer get null.
    try {
        auto* db = Database::getInstance();
        std::unordered_map<long long, std::string> offer;
        for (const auto& r : db->query(
            "SELECT tp.person_id, fh_volunteer_days_text(tp.person_id) AS days "
            "  FROM (SELECT DISTINCT person_id FROM team_persons WHERE removed_at IS NULL) tp "
            " WHERE fh_volunteer_offer(tp.person_id)"))
            if (!r["days"].is_null()) offer[r["person_id"].as<long long>()] = r["days"].c_str();
        std::function<void(nlohmann::json&)> walk = [&](nlohmann::json& j) {
            if (j.is_array()) { for (auto& e : j) walk(e); return; }
            if (!j.is_object()) return;
            const auto pid = j.find("personId");
            if (pid != j.end() && j.contains("outstandingBalance")) {
                const auto it = pid->is_number_integer() ? offer.find(pid->get<long long>()) : offer.end();
                j["volunteerOffer"] = it != offer.end() ? nlohmann::json(it->second) : nlohmann::json(nullptr);
                return;
            }
            for (auto& [k, v] : j.items()) walk(v);
        };
        walk(body);
    } catch (const std::exception& e) {
        std::cerr << "[" << logTag << "] volunteer offer attach failed: " << e.what() << std::endl;
    }

    // 📊 🧪 ⭐ Squad-picking sorts (mig 1399): per player on the board,
    // practices went/expected and trial sessions went/held this club year
    // (fh_selection_scores), plus practices+games answered / asked (mig 1409),
    // plus the score weights.  The board turns these
    // and the card's own dues balance into the ⭐ Score.
    try {
        std::string arr = "{";
        std::unordered_map<long long, bool> seen;
        std::function<void(const nlohmann::json&)> walk = [&](const nlohmann::json& j) {
            if (j.is_array()) { for (const auto& e : j) walk(e); return; }
            if (!j.is_object()) return;
            const auto pid = j.find("personId");
            if (pid != j.end() && pid->is_number_integer() && j.contains("outstandingBalance")) {
                const long long id = pid->get<long long>();
                if (id > 0 && !seen[id]) { arr += (arr.size() > 1 ? "," : "") + std::to_string(id); seen[id] = true; }
                return;
            }
            for (const auto& [k, v] : j.items()) walk(v);
        };
        walk(body);
        arr += "}";
        auto* db = Database::getInstance();
        nlohmann::json sel = nlohmann::json::object();
        if (!seen.empty()) {
            for (const auto& r : db->query(
                "SELECT person_id, attended, expected, trials, trials_held, rsvp_answered, rsvp_asked, "
                "       recent_attended, recent_expected "
                "  FROM fh_selection_scores($1::int[])", {arr}))
                sel[r["person_id"].c_str()] = {
                    {"attended", r["attended"].as<int>()}, {"expected", r["expected"].as<int>()},
                    {"trials", r["trials"].as<int>()}, {"trialsHeld", r["trials_held"].as<int>()},
                    {"rsvpAnswered", r["rsvp_answered"].as<int>()}, {"rsvpAsked", r["rsvp_asked"].as<int>()},
                    // mig 3112: practices in the last recent_practice_days (21)
                    {"recentAttended", r["recent_attended"].as<int>()}, {"recentExpected", r["recent_expected"].as<int>()}};
        }
        body["selection"] = std::move(sel);
        for (const auto& r : db->query(
            "SELECT p.trials_weight::float8 AS tw, p.attendance_weight::float8 AS aw, p.dues_weight::float8 AS dw, "
            "       p.rsvp_weight::float8 AS rw, p.dues_months_to_zero::float8 AS mz, p.recent_practice_days AS rd, "
            "       (SELECT d.monthly_dues_usd::float8 FROM dues_policies d "
            "         WHERE d.club_id = p.club_id AND d.club_section_id IS NULL AND d.effective_from <= now() "
            "         ORDER BY d.effective_from DESC LIMIT 1) AS monthly "
            "  FROM selection_score_policies p "
            " WHERE p.club_id = 134 AND p.effective_from <= CURRENT_DATE "
            " ORDER BY p.effective_from DESC, p.id DESC LIMIT 1"))
            body["selectionPolicy"] = {
                {"trialsWeight", r["tw"].as<double>()}, {"attendanceWeight", r["aw"].as<double>()},
                {"duesWeight", r["dw"].as<double>()}, {"rsvpWeight", r["rw"].as<double>()},
                {"duesMonthsToZero", r["mz"].as<double>()}, {"recentDays", r["rd"].as<int>()},
                {"monthlyDues", r["monthly"].is_null() ? 0.0 : r["monthly"].as<double>()}};
    } catch (const std::exception& e) {
        std::cerr << "[" << logTag << "] selection scores attach failed: " << e.what() << std::endl;
    }
}


// ── Viewer redaction (2026-11-19) ─────────────────────────────────────
namespace {
const std::set<std::string>& moneyKeys() {
    static const std::set<std::string> k{
        "outstandingBalance", "paymentStatus", "lastPaidAt", "lastPaidAmount", "lastPaidType",
        "lastPayments", "paymentsWindow", "paymentsWindowStart", "paymentsWindowTotal",
        "nextBillAmount", "nextBillDate", "isDefault", "daysOverdue", "delinquencyState",
        "lastPayReminder", "amount", "paidAt", "txnType", "balance", "dues", "duesOwed"};
    return k;
}
const std::set<std::string>& contactKeys() {
    static const std::set<std::string> k{"email", "phone", "parentEmail", "parentPhone", "parents"};
    return k;
}
void redactWalk(nlohmann::json& j, bool money, bool contact) {
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end();) {
            if ((money && moneyKeys().count(it.key())) || (contact && contactKeys().count(it.key()))) it = j.erase(it);
            else { redactWalk(it.value(), money, contact); ++it; }
        }
    } else if (j.is_array()) {
        for (auto& x : j) redactWalk(x, money, contact);
    }
}
}  // namespace

void RosterBoardExtras::redactForViewer(nlohmann::json& body, bool isAdmin, bool isStaff) {
    if (isAdmin) return;
    redactWalk(body, true, !isStaff);
}

void RosterBoardExtras::viewerFlags(long long userId, bool* isAdmin, bool* isStaff) {
    *isAdmin = false; *isStaff = false;
    if (userId <= 0) return;
    try {
        auto rows = Database::getInstance()->query(R"SQL(
            SELECT EXISTS (SELECT 1 FROM admins a JOIN admin_levels l ON l.id = a.admin_level_id
                            WHERE a.user_id = $1::int AND l.name IN ('club', 'super')) AS admin,
                   EXISTS (SELECT 1 FROM users u JOIN coaches c ON c.person_id = u.person_id
                             JOIN team_coaches tc ON tc.coach_id = c.id AND tc.ended_at IS NULL
                            WHERE u.id = $1::int) AS coach)SQL", {std::to_string(userId)});
        if (!rows.empty()) {
            *isAdmin = rows[0]["admin"].as<bool>();
            *isStaff = *isAdmin || rows[0]["coach"].as<bool>();
        }
    } catch (const std::exception& e) {
        std::cerr << "[roster-board] viewer flags: " << e.what() << std::endl;   // fail closed: stripped
    }
}
