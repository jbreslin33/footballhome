#include <iostream>
#include <chrono>
#include "PersonFines.h"

#include <cmath>
#include <map>
#include <cstdlib>
#include <sstream>

#include "../database/Database.h"

using nlohmann::json;

PersonFines::PersonFines()
    : db_(Database::getInstance()) {}

namespace {

std::string idList(const std::vector<int>& ids) {
    std::ostringstream s;
    bool first = true;
    for (int id : ids) {
        if (id <= 0) continue;
        if (!first) s << ',';
        s << id;
        first = false;
    }
    return s.str();
}

json strOrNull(const pqxx::row& r, const char* col) {
    return r[col].is_null() ? json(nullptr) : json(std::string(r[col].c_str()));
}

} // namespace

PersonFines::Map PersonFines::monthsFor(const std::vector<int>& personIds, int monthsBack) {
    Map out;
    const std::string ids = idList(personIds);
    if (ids.empty()) return out;
    if (monthsBack <= 0) monthsBack = 3;
    const auto tF0 = std::chrono::steady_clock::now(); auto tF = tF0; std::ostringstream fLog;
    auto fmark = [&](const char* n) { auto now = std::chrono::steady_clock::now(); fLog << " " << n << "=" << std::chrono::duration_cast<std::chrono::milliseconds>(now - tF).count() << "ms"; tF = now; };
    const std::string back = std::to_string(monthsBack - 1);
    // Periods run first Friday → next first Friday, the tuition dates
    // (mig 1207; owner 2026-11-09: "same schedule as tuition").  A period
    // is named for the month it starts in; `cur` is the one running now.
    const std::string cur = "fh_fine_period_month(now())";
    const std::string oldest = "(" + cur + " - interval '" + back + " months')::date";

    // Who is fineable, and since when: on an active team in a section with
    // a fine policy in force today.  `since` is the earliest such policy,
    // so the month boxes never reach back before fines existed.
    std::ostringstream who;
    who << "SELECT tp.person_id, min(fp.effective_from)::text AS since, min(t.club_id) AS club_id,"
        << "       to_char(fh_fine_period_month(min(fp.effective_from)::timestamp AT TIME ZONE 'America/New_York'), 'YYYY-MM') AS since_ym"
        << "  FROM team_persons tp"
        << "  JOIN teams t ON t.id = tp.team_id AND t.is_active AND t.club_section_id IS NOT NULL"
        << "  JOIN fine_policies fp ON fp.club_id = t.club_id"
        << "   AND (fp.club_section_id IS NULL OR fp.club_section_id = t.club_section_id)"
        << "   AND fp.effective_from <= CURRENT_DATE"
        << " WHERE tp.removed_at IS NULL AND tp.person_id IN (" << ids << ")"
        << " GROUP BY tp.person_id";
    auto whoRows = db_->query(who.str());
    fmark("whoRows");
    if (whoRows.empty()) return out;

    // The period boxes: the period running now and the (monthsBack − 1)
    // before it, oldest first, each with its dates (from … to, inclusive).
    std::ostringstream months;
    months << "SELECT to_char(d, 'YYYY-MM') AS ym, to_char(d, 'Mon') AS label,"
           << "       to_char(d, 'YYYY-MM-DD') AS first_day,"
           << "       to_char(fh_first_friday(d::date), 'YYYY-MM-DD') AS first_friday,"
           << "       to_char(fh_first_friday(d::date), 'YYYY-MM-DD') AS period_from,"
           << "       to_char(fh_first_friday((d + interval '1 month')::date) - 1, 'YYYY-MM-DD') AS period_to,"
           << "       to_char(d + interval '1 month', 'YYYY-MM') AS post_ym,"
           << "       to_char(d + interval '1 month', 'Mon') AS post_label,"
           << "       to_char(fh_first_friday((d + interval '1 month')::date), 'YYYY-MM-DD') AS post_first_friday,"
           << "       to_char(now() AT TIME ZONE 'America/New_York', 'YYYY-MM-DD') AS today"
           << "  FROM generate_series(" << oldest << ", " << cur << ", interval '1 month') d ORDER BY d";
    // Only the fineable people go to fh_person_fines, from the first policy
    // date on (11/16 "speed up the fines part too"): #tuition's Men's tab
    // sent all 127 (pickup, coaches' kids…) and the 24-month board reached
    // back to Dec 2024 for fines that start Sep 2026 — same rows, half the
    // work (checked on prod both windows).
    std::string fineIds, minSince;
    for (const auto& w : whoRows) {
        if (!fineIds.empty()) fineIds += ",";
        fineIds += w["person_id"].c_str();
        const std::string sn = w["since"].is_null() ? std::string{} : w["since"].c_str();
        if (!sn.empty() && (minSince.empty() || sn < minSince)) minSince = sn;
    }
    const std::string finesFrom = minSince.empty()
        ? "fh_fine_period_start_of(" + oldest + ")"
        : "GREATEST(fh_fine_period_start_of(" + oldest + "), (" + db_->escape(minSince) + "::date)::timestamp AT TIME ZONE 'America/New_York')";

    auto monthRows = db_->query(months.str());
    fmark("monthRows");

    // Every fine since the first shown period, oldest first, with its label
    // and the period it falls in.
    std::ostringstream fines;
    fines << "SELECT f.person_id, f.fh_event_id, f.event_kind, f.opponent, f.fine_kind, k.label,"
          << "       f.amount_usd::text AS amount, f.response, f.attendance,"
          << "       to_char(fh_fine_period_month(f.starts_at), 'YYYY-MM') AS ym,"
          << "       to_char(f.starts_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS start_iso"
          << "  FROM fh_person_fines(ARRAY[" << fineIds << "]::int[], " << finesFrom << ") f"
          << "  JOIN fine_kinds k ON k.code = f.fine_kind"
          << " ORDER BY f.person_id, f.starts_at";
    auto fineRows = db_->query(fines.str());
    fmark("fineRows");

    // What was added to each player's LeagueApps invoice since the first
    // shown month — amount and day, no description (LA's API has none).
    // Owner 2026-09-27: "you should be able to detect what a charge is for
    // by amount and timing ... when i add 35 due to a player around the 1st
    // friday you know its dues.  when i add a 2nd amount around that time
    // it should match the fines."
    //   from fh_la_due_log_since()   every rise in the invoice's total due
    //                                (la_total_due_changes, mig 511) — the
    //                                line itself, paid or not, however the
    //                                card was later run (owner 2026-10-02:
    //                                "store any diff in total due from la
    //                                and back engineer the amount and
    //                                date").  A rise taken back off by an
    //                                equal fall later is not a posting.
    //   before it                    the card charges (person_payments),
    //                                the only trace there is.
    // Charges land on a first Friday, so they are bucketed by calendar
    // month from the first shown period's month.
    const std::string windowStart = "(" + oldest + "::timestamp AT TIME ZONE 'America/New_York')";
    std::ostringstream charges;
    charges << "SELECT person_id, amount, ym, day FROM ("
            << "SELECT p.id AS person_id, pp.amount::text AS amount, pp.paid_at AS at,"
            << "       to_char(pp.paid_at AT TIME ZONE 'America/New_York', 'YYYY-MM') AS ym,"
            << "       to_char(pp.paid_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD') AS day"
            << "  FROM person_payments pp"
            << "  JOIN persons p ON p.la_user_id::bigint = pp.la_user_id::bigint"
            << " WHERE pp.txn_type = 'Charge' AND p.id IN (" << ids << ")"
            << "   AND pp.paid_at >= " << windowStart
            << "   AND pp.paid_at < COALESCE(fh_la_due_log_since(), 'infinity')"
            << " UNION ALL "
            << "SELECT c.person_id, c.delta_usd::text, c.observed_at,"
            << "       to_char(c.observed_at AT TIME ZONE 'America/New_York', 'YYYY-MM'),"
            << "       to_char(c.observed_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD')"
            << "  FROM la_total_due_changes c"
            << "  LEFT JOIN leagueapps_programs lp ON lp.program_id = c.la_program_id"
            << " WHERE c.person_id IN (" << ids << ") AND c.delta_usd > 0"
            << "   AND c.observed_at >= GREATEST(" << windowStart << ", fh_la_due_log_since())"
            << "   AND (c.la_program_id IS NULL OR (lp.variant IN ('active', 'inactive') AND lp.is_membership))"
            << "   AND NOT EXISTS (SELECT 1 FROM la_total_due_changes n"
            << "                    WHERE n.person_id = c.person_id AND n.delta_usd = -c.delta_usd"
            << "                      AND n.observed_at > c.observed_at)"
            << ") x ORDER BY person_id, at";
    auto chargeRows = db_->query(charges.str());
    fmark("chargeRows");
    struct Charge { double amount; std::string day; bool used = false; bool withFines = false; };
    std::unordered_map<int, std::unordered_map<std::string, std::vector<Charge>>> chargesBy;   // person → ym → charges
    for (const auto& r : chargeRows) {
        chargesBy[r["person_id"].as<int>()][r["ym"].c_str()].push_back(
            Charge{std::atof(r["amount"].c_str()), r["day"].c_str()});
    }

    // Monthly dues rate per club (dues_policies) — the charge that means "dues".
    std::unordered_map<int, double> rateByClub;
    for (const auto& w : whoRows) {
        const int club = w["club_id"].as<int>();
        if (rateByClub.count(club)) continue;
        auto rr = db_->query("SELECT fh_monthly_dues_usd(" + std::to_string(club) + ")::text AS r");
        rateByClub[club] = (rr.empty() || rr[0]["r"].is_null()) ? 0.0 : std::atof(rr[0]["r"].c_str());
    }
    auto same = [](double a, double b) { return std::fabs(a - b) < 0.005; };

    // Disputes on no-show fines (mig 691): (person, event) → status.
    std::map<std::pair<int, long long>, std::string> disputes;
    for (const auto& d : db_->query("SELECT person_id, fh_event_id, status FROM fine_disputes "
                                    " WHERE person_id = ANY(ARRAY[" + ids + "]::int[])"))
        disputes[{d["person_id"].as<int>(), d["fh_event_id"].as<long long>()}] = d["status"].c_str();

    // person → ym → items
    std::unordered_map<int, std::unordered_map<std::string, json>> byPerson;
    std::unordered_map<int, std::unordered_map<std::string, double>> totals;
    for (const auto& r : fineRows) {
        const int pid = r["person_id"].as<int>();
        const std::string ym = r["ym"].c_str();
        const double amount = std::atof(r["amount"].c_str());
        auto& items = byPerson[pid][ym];
        if (!items.is_array()) items = json::array();
        items.push_back({
            {"fhEventId",  r["fh_event_id"].as<long long>()},
            {"startAt",    r["start_iso"].c_str()},
            {"eventKind",  r["event_kind"].c_str()},
            {"opponent",   strOrNull(r, "opponent")},
            {"kind",       r["fine_kind"].c_str()},
            {"label",      r["label"].c_str()},
            {"amount",     amount},
            {"response",   strOrNull(r, "response")},
            {"attendance", strOrNull(r, "attendance")},
            // Only a said-yes / marked-absent fine can be disputed (mig 691).
            {"disputable", std::string(r["fine_kind"].c_str()).rfind("no_show", 0) == 0},
            {"dispute",    [&]() -> json {
                auto it = disputes.find({pid, r["fh_event_id"].as<long long>()});
                return it == disputes.end() ? json(nullptr) : json(it->second); }()},
        });
        totals[pid][ym] += amount;
    }

    const std::string currentYm = monthRows.empty() ? std::string{} : std::string(monthRows.back()["ym"].c_str());
    const std::string today     = monthRows.empty() ? std::string{} : std::string(monthRows.back()["today"].c_str());
    for (const auto& w : whoRows) {
        const int pid = w["person_id"].as<int>();
        const std::string since = w["since"].c_str();          // YYYY-MM-DD
        const std::string sinceYm = w["since_ym"].c_str();   // the period fines began in
        const double rate = rateByClub[w["club_id"].as<int>()];
        auto& myCharges = chargesBy[pid];

        // The dues charge of a month, claimed first so a $35 fine total can
        // never be mistaken for it:
        //   1. the first charge equal to the rate;
        //   2. one equal to the rate + the fines that post that month — dues
        //      and fines added between two syncs arrive as one move.  Left
        //      for the fines box to claim too (withFines);
        //   3. a whole number of months in one — a catch-up, or a card run
        //      that swept two installments (David Naranjo's $70, 2026-10-02);
        //   4. anything else above the rate, in a month a month of fines
        //      posts in — the bill went on as dues + fines and the fines are
        //      the difference (owner 2026-10-06: "instead of 35 they will owe
        //      35+ ... you would then be able to tell i fined them and how
        //      much by deducting the diff").  Left for the fines box too.
        auto duesChargeIn = [&](const std::string& ym) -> Charge* {
            auto it = myCharges.find(ym);
            if (it == myCharges.end()) return nullptr;
            for (auto& c : it->second) if (!c.used && same(c.amount, rate)) { c.used = true; return &c; }
            double finesDue = 0;
            bool finesPostHere = false;
            for (const auto& m : monthRows) {
                if (ym != m["post_ym"].c_str()) continue;
                const std::string fineYm = m["ym"].c_str();
                if (fineYm >= sinceYm) finesPostHere = true;
                if (totals[pid].count(fineYm)) finesDue = totals[pid][fineYm];
            }
            if (finesDue > 0.005) {
                for (auto& c : it->second) if (!c.used && same(c.amount, rate + finesDue)) { c.withFines = true; return &c; }
            }
            for (auto& c : it->second) {
                if (c.used || c.withFines || rate <= 0) continue;
                const double months = c.amount / rate;
                if (months > 1.5 && months < 12.5 && same(months, std::round(months))) { c.used = true; return &c; }
            }
            if (finesPostHere && rate > 0) {
                for (auto& c : it->second) if (!c.used && c.amount > rate + 0.005) { c.withFines = true; return &c; }
            }
            return nullptr;
        };
        std::unordered_map<std::string, Charge*> duesByYm;
        auto duesFor = [&](const std::string& ym) -> Charge* {
            auto f = duesByYm.find(ym);
            if (f != duesByYm.end()) return f->second;
            Charge* c = duesChargeIn(ym);
            duesByYm[ym] = c;
            return c;
        };
        for (const auto& m : monthRows) { duesFor(m["ym"].c_str()); duesFor(m["post_ym"].c_str()); }
        // What a charge says about fines: all of it, or what is left of a
        // dues + fines bill once the dues come off.
        auto finesPart = [&](const Charge& c) { return c.withFines ? c.amount - rate : c.amount; };

        json monthsJson = json::array();
        double total = 0;
        for (const auto& m : monthRows) {
            const std::string ym = m["ym"].c_str();
            if (ym < sinceYm) continue;                           // before fines existed
            const double t = totals[pid].count(ym) ? totals[pid][ym] : 0.0;
            json items = byPerson[pid].count(ym) ? byPerson[pid][ym] : json::array();

            // Posting: the month's fines go on LA with the NEXT month's dues
            // (first Friday).  posted = a charge that month equal to the
            // fine total (or to dues + fines in one); drift = a charge is
            // there for another amount — the total has since moved, or the
            // bill went on with a different sum on top of the dues
            // (postedAmount is that difference); not_posted = the first
            // Friday has passed with nothing; due = not yet time; nothing =
            // no fines to post.
            const std::string postYm = m["post_ym"].c_str();
            const std::string postFri = m["post_first_friday"].c_str();
            json posting = {{"month", postYm}, {"label", m["post_label"].c_str()}, {"firstFriday", postFri},
                            {"status", "nothing"}, {"postedAmount", nullptr}, {"postedOn", nullptr}};
            if (t > 0.005) {
                Charge* hit = nullptr;
                Charge* near = nullptr;
                auto it = myCharges.find(postYm);
                if (it != myCharges.end()) {
                    for (auto& c : it->second) {
                        if (c.used) continue;
                        if (same(finesPart(c), t) || (!c.withFines && same(c.amount, rate + t))) { hit = &c; break; }
                        if (!near || std::fabs(finesPart(c) - t) < std::fabs(finesPart(*near) - t)) near = &c;
                    }
                }
                if (hit) {
                    hit->used = true;
                    posting["status"] = "posted";
                    posting["postedAmount"] = t;
                    posting["postedOn"] = hit->day;
                } else if (near && (near->withFines || today >= postFri)) {
                    near->used = true;
                    posting["status"] = "drift";
                    posting["postedAmount"] = finesPart(*near);
                    posting["postedOn"] = near->day;
                } else if (today >= postFri) {
                    posting["status"] = "not_posted";
                } else {
                    posting["status"] = "due";
                }
            } else {
                // Nothing worked out, yet the bill went on above the dues:
                // the difference is a fine added by hand.
                auto it = myCharges.find(postYm);
                if (it != myCharges.end()) {
                    for (auto& c : it->second) {
                        if (c.used || !c.withFines) continue;
                        c.used = true;
                        posting["status"] = "drift";
                        posting["postedAmount"] = finesPart(c);
                        posting["postedOn"] = c.day;
                        break;
                    }
                }
            }

            monthsJson.push_back({
                {"month",   ym},
                {"label",   m["label"].c_str()},
                {"from",    m["period_from"].c_str()},          // first Friday
                {"to",      m["period_to"].c_str()},            // day before the next one
                {"current", ym == currentYm},
                {"total",   t},
                {"items",   std::move(items)},
                {"posting", std::move(posting)},
            });
            total += t;
        }

        // This month's dues: posted when a charge equal to the rate exists
        // this month; not_posted once its first Friday has passed; due before.
        json dues = nullptr;
        if (!monthRows.empty() && rate > 0) {
            const auto& cur = monthRows.back();
            const std::string curFri = cur["first_friday"].c_str();
            Charge* d = duesFor(currentYm);
            dues = {{"month", currentYm}, {"label", cur["label"].c_str()}, {"rate", rate}, {"firstFriday", curFri},
                    {"status", d ? "posted" : (today >= curFri ? "not_posted" : "due")},
                    {"postedOn", d ? json(d->day) : json(nullptr)}};
        }

        out[pid] = json{{"since", since}, {"total", total}, {"months", std::move(monthsJson)}, {"dues", std::move(dues)}};
    }
    fmark("rest");
    std::cerr << "[PersonFines::monthsFor n=" << personIds.size() << " months=" << monthsBack << "]" << fLog.str() << std::endl;
    return out;
}

json PersonFines::rulesFor(int personId) {
    json rules = json::array();
    if (personId <= 0) return rules;
    auto rows = db_->query(
        "SELECT DISTINCT ON (k.sort_order) k.code, k.label, r.amount::text AS amount"
        "  FROM fine_kinds k"
        "  JOIN LATERAL ("
        "    SELECT fh_fine_amount_usd(t.club_id, t.club_section_id, k.code, CURRENT_DATE) AS amount"
        "      FROM team_persons tp JOIN teams t ON t.id = tp.team_id AND t.is_active"
        "     WHERE tp.person_id = $1::int AND tp.removed_at IS NULL AND t.club_section_id IS NOT NULL"
        "     ORDER BY amount DESC NULLS LAST LIMIT 1) r ON true"
        " WHERE r.amount IS NOT NULL AND r.amount > 0"
        " ORDER BY k.sort_order",
        {std::to_string(personId)});
    for (const auto& r : rows) {
        rules.push_back({{"kind", r["code"].c_str()}, {"label", r["label"].c_str()},
                         {"amount", std::atof(r["amount"].c_str())}});
    }
    return rules;
}
