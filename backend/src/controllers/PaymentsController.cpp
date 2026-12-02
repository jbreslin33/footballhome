#include "PaymentsController.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../database/Database.h"
#include "../models/PersonPayments.h"
#include "../models/PayReminderLog.h"
#include "../models/PersonActivity.h"
#include "../models/PersonFines.h"
#include "../models/PaymentsOverview.h"
#include "../models/DuesLedger.h"
#include "../models/WelcomeLog.h"
#include "../database/Database.h"
#include "../services/LaProgramSync.h"
#include "../services/LeagueFormSync.h"
#include "../third_party/json.hpp"

using nlohmann::json;

namespace {

// Env-int reader used to keep programme IDs overridable at deploy time
// without recompiling (mirrors YouthRoster / LaPool convention).
int envIntOr(const char* name, int fallback) {
    const char* v = std::getenv(name);
    if (!v || !*v) return fallback;
    try { return std::stoi(v); }
    catch (const std::exception&) { return fallback; }
}

std::string jsonEscape(const std::string& s) {
    return json(s).dump();
}

Response badRequest(const std::string& msg) {
    std::ostringstream body;
    body << "{\"error\":" << jsonEscape(msg) << "}";
    return Response(HttpStatus::BAD_REQUEST, body.str());
}

Response internalErr(const std::string& msg) {
    std::ostringstream body;
    body << "{\"error\":" << jsonEscape(msg) << "}";
    return Response(HttpStatus::INTERNAL_SERVER_ERROR, body.str());
}

} // namespace

PaymentsController::PaymentsController()
    : payments_        (std::make_unique<PersonPayments>()),
      mensProgramId_   (envIntOr("LEAGUEAPPS_MENS_PROGRAM_ID",         5039300)),
      womensProgramId_ (envIntOr("LEAGUEAPPS_WOMENS_PROGRAM_ID",       5039340)),
      boysProgramId_   (envIntOr("LEAGUEAPPS_BOYS_CLUB_PROGRAM_ID",    5039252)),
      girlsProgramId_  (envIntOr("LEAGUEAPPS_GIRLS_CLUB_PROGRAM_ID",   5039357)),
      mensInactiveProgramId_   (envIntOr("LEAGUEAPPS_MENS_INACTIVE_PROGRAM_ID",   5093107)),
      womensInactiveProgramId_ (envIntOr("LEAGUEAPPS_WOMENS_INACTIVE_PROGRAM_ID", 5114228)),
      boysInactiveProgramId_   (envIntOr("LEAGUEAPPS_BOYS_INACTIVE_PROGRAM_ID",   0)),
      girlsInactiveProgramId_  (envIntOr("LEAGUEAPPS_GIRLS_INACTIVE_PROGRAM_ID",  0)),
      // leagueapps_programs variant='pickup' rows.
      mensPickupProgramId_     (envIntOr("LEAGUEAPPS_MENS_PICKUP_PROGRAM_ID",     5070075)),
      womensPickupProgramId_   (envIntOr("LEAGUEAPPS_WOMENS_PICKUP_PROGRAM_ID",   5064686)),
      boysPickupProgramId_     (envIntOr("LEAGUEAPPS_BOYS_PICKUP_PROGRAM_ID",     5064618)),
      girlsPickupProgramId_    (envIntOr("LEAGUEAPPS_GIRLS_PICKUP_PROGRAM_ID",    5064662)) {}

PaymentsController::~PaymentsController() = default;

void PaymentsController::registerRoutes(Router& router, const std::string& prefix) {
    // ── Summary + Projections at the top of #payments (migration 489) ──
    // laGet syncs all four active membership programs first (LA → DB →
    // render), then PaymentsOverview reads the balances it just wrote.
    laGet(router, prefix + "/overview", {mensProgramId_, womensProgramId_, boysProgramId_, girlsProgramId_},
        [this](const Request& req, const LaSyncMap&) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleOverview(req);
        });

    // ── The money, not the members (owner 11/16): every soccer payment by
    // section and month since the books start — #tuition's money boxes. ──
    router.get(prefix + "/ledger", [this](const Request& req) {
        if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
        try { return jsonResponse(DuesLedger::byMonth(WelcomeLog::kLighthouseClubId).dump()); }
        catch (const std::exception& e) { std::cerr << "[payments ledger] " << e.what() << std::endl; return errorResponse(HttpStatus::INTERNAL_SERVER_ERROR, "Could not read the payments."); }
    });

    // ── Payment history per program ──
    // Every route below is registered through laGet(), which mandates a
    // LaProgramSync::run() for {programId} BEFORE the handler runs.  That
    // satisfies the STRICT rule (LA → DB → render) — see
    // .github/copilot-instructions.md § Membership Data Flow.  The
    // handler still calls payments_->syncFromLa() for the LA
    // transactions-2 cursor (separate from the program registration
    // sync that laGet handles).
    laGet(router, prefix + "/mens", {mensProgramId_},
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetForProgram("mens", mensProgramId_, sync);
        });
    laGet(router, prefix + "/womens", {womensProgramId_},
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetForProgram("womens", womensProgramId_, sync);
        });
    laGet(router, prefix + "/boys", {boysProgramId_},
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetForProgram("boys", boysProgramId_, sync);
        });
    laGet(router, prefix + "/girls", {girlsProgramId_},
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetForProgram("girls", girlsProgramId_, sync);
        });

    // ── Members board per program ──
    // Members view — one row per person on the program, joined with the
    // last-2-calendar-months window of transactions + lifetime aggregates
    // + computed status ("what have you done for me lately").  Uses the
    // LaSyncMap payload to reconcile LA's authoritative paymentStatus
    // against our locally computed status.
    // Each category's sync list includes its "inactive" sub-program
    // (when configured) alongside the active one, so laGet's pre-dispatch
    // sync (§ Membership Data Flow) refreshes both before the handler
    // reads person_la_memberships.
    std::vector<int> mensMembersPrograms = {mensProgramId_};
    if (mensInactiveProgramId_ > 0) mensMembersPrograms.push_back(mensInactiveProgramId_);
    if (mensPickupProgramId_ > 0) mensMembersPrograms.push_back(mensPickupProgramId_);
    laGet(router, prefix + "/mens/members", mensMembersPrograms,
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetMembersForProgram("mens", mensProgramId_, mensInactiveProgramId_, mensPickupProgramId_, sync);
        });
    std::vector<int> womensMembersPrograms = {womensProgramId_};
    if (womensInactiveProgramId_ > 0) womensMembersPrograms.push_back(womensInactiveProgramId_);
    if (womensPickupProgramId_ > 0) womensMembersPrograms.push_back(womensPickupProgramId_);
    laGet(router, prefix + "/womens/members", womensMembersPrograms,
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetMembersForProgram("womens", womensProgramId_, womensInactiveProgramId_, womensPickupProgramId_, sync);
        });
    std::vector<int> boysMembersPrograms = {boysProgramId_};
    if (boysInactiveProgramId_ > 0) boysMembersPrograms.push_back(boysInactiveProgramId_);
    if (boysPickupProgramId_ > 0) boysMembersPrograms.push_back(boysPickupProgramId_);
    laGet(router, prefix + "/boys/members", boysMembersPrograms,
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetMembersForProgram("boys", boysProgramId_, boysInactiveProgramId_, boysPickupProgramId_, sync);
        });
    std::vector<int> girlsMembersPrograms = {girlsProgramId_};
    if (girlsInactiveProgramId_ > 0) girlsMembersPrograms.push_back(girlsInactiveProgramId_);
    if (girlsPickupProgramId_ > 0) girlsMembersPrograms.push_back(girlsPickupProgramId_);
    laGet(router, prefix + "/girls/members", girlsMembersPrograms,
        [this](const Request& req, const LaSyncMap& sync) {
            if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
            return this->handleGetMembersForProgram("girls", girlsProgramId_, girlsInactiveProgramId_, girlsPickupProgramId_, sync);
        });

    // GET /api/payments/standing?person_ids=1,2,3 — one line per player card
    // (owner 2026-11-03: "need last rsvp on all cards so i know if a player
    // is ghost lol and dues standing").  Reads the DB as the last sync left
    // it (cards render often; Membership → Sync now refreshes); no LA call.
    router.get(prefix + "/standing", [this](const Request& req) {
        if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
        return this->handleStanding(req);
    });

    // GET /api/payments/bounced — ↩️ bank payments LA took back (owner 12/02
    // "can we get list of failed bank payments in money? as a pill? n chrono
    // order", after Jesueth Arce Jimenez's parent's 12 bank tries all bounced).
    // A bank (ACH) payment LA later stops returning = the bank sent it back;
    // the 6-hourly reconcile moves those rows to person_payments_la_dropped
    // (mig 1370).  Oldest try first, current members only.  DB only, no LA call.
    router.get(prefix + "/bounced", [this](const Request& req) {
        if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
        nlohmann::json out = nlohmann::json::array();
        auto* db = Database::getInstance();
        const auto rows = db->query(R"SQL(
            SELECT d.id,
                   d.row_data->>'paid_at'                       AS paid_at,
                   TO_CHAR(d.dropped_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS dropped_at,
                   COALESCE(d.row_data->>'amount', '0')          AS amount,
                   COALESCE(d.row_data->>'txn_type', '')         AS txn_type,
                   TRIM(COALESCE(d.row_data->>'first_name', '') || ' ' || COALESCE(d.row_data->>'last_name', '')) AS payer,
                   COALESCE(d.row_data->>'program_name', '')     AS program_name,
                   m.person_id,
                   TRIM(COALESCE(p.first_name, '') || ' ' || COALESCE(p.last_name, '')) AS member,
                   p.la_user_id                                  AS member_la_user_id,
                   (m.la_amount_owed_cents - m.la_amount_paid_cents) AS due_cents,
                   m.months_overdue
              FROM person_payments_la_dropped d
              LEFT JOIN LATERAL (
                   SELECT x.person_id, x.la_amount_owed_cents, x.la_amount_paid_cents, x.months_overdue
                     FROM person_la_memberships x
                    WHERE x.la_registration_id::text = d.row_data->>'la_registration_id'
                    ORDER BY x.ended_at IS NULL DESC, x.id DESC LIMIT 1) m ON true
              LEFT JOIN persons p ON p.id = m.person_id
             -- Members only (owner 12/02 "don't show pickup guys on there" ·
             -- "only members"): the payer's player holds an open active
             -- membership — pickup, camps and basketball are left out.
             WHERE EXISTS (
                     SELECT 1 FROM person_la_memberships am
                       JOIN leagueapps_programs alp ON alp.program_id = am.la_program_id
                      WHERE am.person_id = m.person_id AND am.ended_at IS NULL
                        AND alp.variant = 'active' AND alp.is_membership)
             ORDER BY d.row_data->>'paid_at', d.id
        )SQL");
        for (const auto& r : rows) {
            auto str = [&](const char* c) { return r[c].is_null() ? std::string{} : std::string(r[c].c_str()); };
            out.push_back({
                {"id",           r["id"].as<long long>()},
                {"paid_at",      str("paid_at")},
                {"dropped_at",   str("dropped_at")},
                {"amount",       std::atof(str("amount").c_str())},
                {"txn_type",     str("txn_type")},
                {"payer",        str("payer")},
                {"program_name", str("program_name")},
                {"person_id",    r["person_id"].is_null() ? nlohmann::json(nullptr) : nlohmann::json(r["person_id"].as<long long>())},
                {"member",       str("member")},
                {"member_la_user_id", str("member_la_user_id")},
                {"due_usd",      r["due_cents"].is_null() ? nlohmann::json(nullptr) : nlohmann::json(r["due_cents"].as<long long>() / 100.0)},
                {"months_overdue", r["months_overdue"].is_null() ? 0 : r["months_overdue"].as<int>()},
            });
        }
        return jsonResponse(nlohmann::json{{"bounced", out}}.dump());
    });

    // POST /api/payments/members/:regId/next-due
    // Write-only endpoint (operator override).  No LA-derived RENDER on
    // the response body (just {ok:true, laRegistrationId, nextDueAt,
    // nextDueSource}) so this stays on router.post and is exempt from
    // the STRICT rule — see enforce-la-sync.sh whitelist.
    router.post(prefix + "/members/:regId/next-due", [this](const Request& req) {
        if (!requireAdminLevel(req, {"club", "super"})) return errorResponse(denialStatus(req), "Unauthorized");
        return this->handleSetNextDue(req);
    });
}

Response PaymentsController::handleGetForProgram(const std::string& programKey,
                                                 long long programId,
                                                 const LaSyncMap& sync) {
    // The `laGet` wrapper already ran LaProgramSync::run(programId) before
    // dispatching here, so person_la_memberships is already refreshed.
    // The `sync` map is unused on this endpoint (the response is payment
    // transactions, not member rows) but we accept it to keep every
    // laGet handler signature identical — grep-friendly + refactor-safe.
    (void)sync;

    // Sync new LA transactions first so the payments table reflects
    // reality on every page hit.  Non-fatal — we still return whatever
    // we have persisted if the sync fails.
    try {
        payments_->syncFromLa();
    } catch (const std::exception& e) {
        std::cerr << "[PaymentsController] sync failed: " << e.what() << std::endl;
    }

    std::vector<PersonPayments::PaymentRow> rows;
    try {
        rows = payments_->loadAllByProgram(programId);
    } catch (const std::exception& e) {
        return internalErr(std::string("Failed to load payments: ") + e.what());
    }

    json payments = json::array();
    double totalPositive = 0.0;
    double totalRefunds  = 0.0;
    std::string programName;
    for (const auto& r : rows) {
        if (programName.empty() && !r.programName.empty()) programName = r.programName;
        // Split totals so the UI can show gross + refund at a glance.
        if (r.txnType == "Refund" || r.txnType == "Partial Refund") totalRefunds  += r.amount;
        else                                                        totalPositive += r.amount;

        json j = json::object();
        j["transactionId"]  = r.transactionId;
        j["userId"]         = r.userId;
        j["registrationId"] = r.registrationId ? json(r.registrationId) : json(nullptr);
        j["invoiceId"]      = r.invoiceId      ? json(r.invoiceId)      : json(nullptr);
        j["firstName"]      = r.firstName;
        j["lastName"]       = r.lastName;
        j["programName"]    = r.programName;
        j["amount"]         = r.amount;
        j["netAmount"]      = r.hasNetAmount ? json(r.netAmount) : json(nullptr);
        j["gateway"]        = r.gateway;
        j["txnType"]        = r.txnType;
        j["paidAt"]         = r.paidAt.empty() ? json(nullptr) : json(r.paidAt);
        payments.push_back(std::move(j));
    }

    json out = json::object();
    out["program"]       = programKey;
    out["programId"]     = programId;
    out["programName"]   = programName;
    out["total"]         = payments.size();
    out["totalPositive"] = totalPositive;
    out["totalRefunds"]  = totalRefunds;
    out["payments"]      = std::move(payments);
    return Response(HttpStatus::OK, out.dump());
}

Response PaymentsController::handleGetMembersForProgram(const std::string& programKey,
                                                        long long programId,
                                                        long long inactiveProgramId,
                                                        long long pickupProgramId,
                                                        const LaSyncMap& sync) {
    // 1. Membership state has ALREADY been refreshed by laGet's wrapper
    //    (LaProgramSync::run(programId) fired before dispatch).  All we
    //    need from the sync result is LA's authoritative
    //    paymentByRegistration map for the reconciliation pass below.
    //    If the sync entry is absent, the sync failed — laReachable
    //    stays false and step 5 no-ops (every member gets
    //    discrepancy=null) rather than misclassifying.
    // Stage timing (11/16 #tuition load): one stderr line per request.
    const auto tStage0 = std::chrono::steady_clock::now();
    auto tStage = tStage0;
    std::ostringstream stageLog;
    auto mark = [&](const char* name) {
        const auto now = std::chrono::steady_clock::now();
        stageLog << " " << name << "=" << std::chrono::duration_cast<std::chrono::milliseconds>(now - tStage).count() << "ms";
        tStage = now;
    };
    std::unordered_map<long long, LaProgramSync::LaPayment> laPayments;
    bool laReachable = false;
    if (auto it = sync.find(static_cast<int>(programId)); it != sync.end()) {
        laPayments = it->second.paymentByRegistration;
        laReachable = true;
    } else {
        std::cerr << "[PaymentsController::members] LaSyncMap missing program "
                  << programId << " — reconciliation disabled this request"
                  << std::endl;
    }

    // Inactive-program LA payments — same sync map, keyed off the
    // inactive program id instead.  laGet's wrapper already fires
    // LaProgramSync::run() for this id too (see mensInactiveProgramId_
    // etc. in registerRoutes), so the balances are sitting in `sync`
    // unused until now.
    std::unordered_map<long long, LaProgramSync::LaPayment> laPaymentsInactive;
    bool laReachableInactive = false;
    if (inactiveProgramId > 0) {
        if (auto it = sync.find(static_cast<int>(inactiveProgramId)); it != sync.end()) {
            laPaymentsInactive = it->second.paymentByRegistration;
            laReachableInactive = true;
        }
    }

    // Pickup-program LA payments (same sync map) — the balance of a member
    // whose registration currently sits in pickup.
    std::unordered_map<long long, LaProgramSync::LaPayment> laPaymentsPickup;
    bool laReachablePickup = false;
    if (pickupProgramId > 0) {
        if (auto it = sync.find(static_cast<int>(pickupProgramId)); it != sync.end()) {
            laPaymentsPickup = it->second.paymentByRegistration;
            laReachablePickup = true;
        }
    }

    // 2. Refresh payment cursor — cheap after the first pass on this
    //    process (0 rows once caught up).
    try {
        payments_->syncFromLa();
    } catch (const std::exception& e) {
        std::cerr << "[PaymentsController::members] payments sync failed: " << e.what() << std::endl;
    }

    mark("txnSync");
    // 3. Load the joined + windowed report.
    std::vector<PersonPayments::MemberRow> rows;
    try {
        rows = payments_->loadMembersForProgram(programId);
    } catch (const std::exception& e) {
        return internalErr(std::string("Failed to load members: ") + e.what());
    }

    // 3b. Members moved to the category's "inactive" sub-program
    // (migration 266 — 2-months-unpaid, moved off the active LA program
    // so they drop off rosters/pool, but ops still needs to see them here
    // to monitor for reactivation).  No LA reconciliation for these —
    // their laRegistrationId belongs to a different program than the one
    // `sync`/`laPayments` was built for.
    std::vector<PersonPayments::MemberRow> inactiveRows;
    if (inactiveProgramId > 0) {
        try {
            inactiveRows = payments_->loadMembersForProgram(inactiveProgramId);
        } catch (const std::exception& e) {
            std::cerr << "[PaymentsController::members] inactive-program load failed: "
                      << e.what() << std::endl;
        }
    }

    // 3c. Members whose registration currently sits in the category's
    // pickup program.  They are club members for dues (the registration —
    // and every payment on it — moves with them), so they join the active
    // list: same status sections, same counts, a Pickup chip on the card.
    // A person already on the active list keeps that row.
    if (pickupProgramId > 0) {
        try {
            std::unordered_set<int> onActive;
            for (const auto& m : rows) if (m.personId) onActive.insert(m.personId);
            for (auto& m : payments_->loadMembersForProgram(pickupProgramId)) {
                if (m.personId && onActive.count(m.personId)) continue;
                m.variant = "pickup";
                rows.push_back(std::move(m));
            }
        } catch (const std::exception& e) {
            std::cerr << "[PaymentsController::members] pickup-program load failed: "
                      << e.what() << std::endl;
        }
    }

    mark("loadRows");
    // 4. Serialise.  Counts per status let the tile badge / summary strip
    //    render "N need attention" without a second query.
    //
    // 5. Reconcile against LA (inline with serialisation).  For every
    //    member we compare:
    //      • net local paid  = totalPaid − totalRefunded
    //      • LA authoritative amountPaid
    //      • our derived status vs LA `paymentStatus` (PAID/PARTIAL/UNPAID)
    //    Rules:
    //      • net local paid differs from LA by > $0.01           → mismatch
    //      • LA says PAID/PARTIAL and our status = 'never'       → mismatch
    //      • LA says UNPAID and our status = 'current'/'behind'  → mismatch
    //    Each mismatch is:
    //      • logged to stderr (so ops sees drift without polling the API)
    //      • attached to the member row under `discrepancy`
    //      • counted into a top-level `reconciliation` block with a
    //        compact `mismatches` list the frontend can render as a
    //        red-badge warning strip.
    json members = json::array();
    json mismatches = json::array();
    int cCurrent = 0, cBehind = 0, cOverdue = 0, cNever = 0, cVolunteer = 0, cInjured = 0, cScholarship = 0, cFinalNotice = 0;
    for (const auto& m : rows) {
        if      (m.status == "current") ++cCurrent;
        else if (m.status == "behind")  ++cBehind;
        else if (m.status == "overdue") ++cOverdue;
        else if (m.status == "never")   ++cNever;
        else if (m.status == "volunteer") ++cVolunteer;
        else if (m.status == "injured")   ++cInjured;
        else if (m.status == "scholarship") ++cScholarship;

        json row = json::object();
        row["personId"]         = m.personId;
        row["laUserId"]         = m.laUserId;
        row["laRegistrationId"] = m.laRegistrationId ? json(m.laRegistrationId) : json(nullptr);
        row["firstName"]     = m.firstName;
        row["lastName"]      = m.lastName;
        row["dob"]           = m.dob.empty()   ? json(nullptr) : json(m.dob);
        row["email"]         = m.email.empty() ? json(nullptr) : json(m.email);
        row["phone"]         = m.phone.empty() ? json(nullptr) : json(m.phone);
        row["phoneSms"]      = m.phoneSms;
        row["phoneCall"]     = m.phoneCall;
        row["laRegisteredAt"] = m.laRegisteredAt.empty() ? json(nullptr) : json(m.laRegisteredAt);
        row["status"]        = m.status;
        row["monthsOverdue"] = (m.monthsOverdue < 0) ? json(nullptr) : json(m.monthsOverdue);
        row["totalPaid"]     = m.totalPaid;
        row["totalRefunded"] = m.totalRefunded;
        row["txnCount"]      = m.txnCount;
        row["firstPaidAt"]   = m.firstPaidAt.empty() ? json(nullptr) : json(m.firstPaidAt);
        row["lastPaidAt"]    = m.lastPaidAt.empty()  ? json(nullptr) : json(m.lastPaidAt);
        row["lastAmount"]    = m.lastAmount;
        row["daysOverdue"]   = m.daysOverdue;
        row["nextDueAt"]     = m.nextDueAt.empty()     ? json(nullptr) : json(m.nextDueAt);
        row["nextDueSource"] = m.nextDueSource.empty() ? json(nullptr) : json(m.nextDueSource);
        row["finalNotice"]   = m.finalNotice;
        row["upcomingDueAt"] = m.upcomingDueAt.empty() ? json(nullptr) : json(m.upcomingDueAt);
        const bool isPickup  = m.variant == "pickup";
        row["variant"]       = isPickup ? "pickup" : "active";
        if (m.finalNotice) ++cFinalNotice;

        // Reconciliation.  Skip entirely if LA was unreachable OR if we
        // never resolved a registrationId for this membership row (e.g.
        // an ancient row from before migration 081 that hasn't been
        // touched by a re-sync yet).
        json discrepancy = json(nullptr);
        const auto& laMap      = isPickup ? laPaymentsPickup : laPayments;
        const bool  laMapReady = isPickup ? laReachablePickup : laReachable;
        if (laMapReady && m.laRegistrationId != 0) {
            auto it = laMap.find(m.laRegistrationId);
            if (it != laMap.end()) {
                const auto& la = it->second;
                row["laAmountPaid"]         = la.amountPaid;
                row["laOutstandingBalance"] = la.outstanding;
                row["laPaymentStatus"]      = la.paymentStatus.empty()
                                              ? json(nullptr)
                                              : json(la.paymentStatus);

                const double netLocal = m.totalPaid - m.totalRefunded;
                const double delta    = netLocal - la.amountPaid;
                std::vector<std::string> reasons;
                if (std::fabs(delta) > 0.01) {
                    reasons.push_back("amount_mismatch");
                }
                if ((la.paymentStatus == "PAID" || la.paymentStatus == "PARTIAL")
                     && la.amountPaid >= 1.0
                     && m.status == "never") {
                    reasons.push_back("la_paid_ours_never");
                }
                if (la.paymentStatus == "UNPAID" && la.amountPaid < 0.01
                    && (m.status == "current" || m.status == "behind")) {
                    reasons.push_back("la_unpaid_ours_current");
                }
                if (!reasons.empty()) {
                    json d = json::object();
                    d["reasons"]         = reasons;
                    d["laAmountPaid"]    = la.amountPaid;
                    d["localNetPaid"]    = netLocal;
                    d["delta"]           = delta;
                    d["laPaymentStatus"] = la.paymentStatus.empty()
                                           ? json(nullptr) : json(la.paymentStatus);
                    d["ourStatus"]       = m.status;
                    discrepancy = d;

                    // Compact summary for the top-level `reconciliation`.
                    json mm = json::object();
                    mm["personId"]         = m.personId;
                    mm["laRegistrationId"] = m.laRegistrationId;
                    mm["firstName"]        = m.firstName;
                    mm["lastName"]         = m.lastName;
                    mm["reasons"]          = reasons;
                    mm["laAmountPaid"]     = la.amountPaid;
                    mm["localNetPaid"]     = netLocal;
                    mm["laPaymentStatus"]  = la.paymentStatus.empty()
                                             ? json(nullptr) : json(la.paymentStatus);
                    mm["ourStatus"]        = m.status;
                    mismatches.push_back(std::move(mm));

                    std::cerr << "[reconcile] program=" << programKey
                              << " reg=" << m.laRegistrationId
                              << " person=" << m.personId
                              << " (" << m.firstName << " " << m.lastName << ")"
                              << " laPaid=" << la.amountPaid
                              << " ourPaid=" << netLocal
                              << " laStatus=" << (la.paymentStatus.empty()
                                                  ? std::string("null")
                                                  : la.paymentStatus)
                              << " ourStatus=" << m.status
                              << " reasons=";
                    for (size_t i = 0; i < reasons.size(); ++i) {
                        std::cerr << (i ? "," : "") << reasons[i];
                    }
                    std::cerr << std::endl;
                }
            } else {
                // Our membership row references a registrationId LA no
                // longer returns for this program (deleted / superseded
                // registration).  Not a payment discrepancy per se, but
                // worth flagging so the operator knows the local row
                // needs pruning.
                json d = json::object();
                d["reasons"] = json::array({ "la_registration_missing" });
                d["ourStatus"] = m.status;
                discrepancy = d;

                json mm = json::object();
                mm["personId"]         = m.personId;
                mm["laRegistrationId"] = m.laRegistrationId;
                mm["firstName"]        = m.firstName;
                mm["lastName"]         = m.lastName;
                mm["reasons"]          = json::array({ "la_registration_missing" });
                mm["ourStatus"]        = m.status;
                mismatches.push_back(std::move(mm));
            }
        }
        row["discrepancy"] = discrepancy;

        json txns = json::array();
        for (const auto& t : m.recentTxns) {
            json j = json::object();
            j["transactionId"] = t.transactionId;
            j["amount"]        = t.amount;
            j["txnType"]       = t.txnType;
            j["paidAt"]        = t.paidAt.empty() ? json(nullptr) : json(t.paidAt);
            j["gateway"]       = t.gateway;
            txns.push_back(std::move(j));
        }
        row["recentTransactions"] = std::move(txns);
        // Budget-year payments for the month pills (owner 2026-11-11).
        json yearTxns = json::array();
        for (const auto& t : m.yearTxns) {
            yearTxns.push_back({{"transactionId", t.transactionId}, {"amount", t.amount}, {"txnType", t.txnType},
                                {"paidAt", t.paidAt.empty() ? json(nullptr) : json(t.paidAt)}, {"gateway", t.gateway}, {"cleared", t.cleared}});
        }
        row["yearTransactions"] = std::move(yearTxns);
        members.push_back(std::move(row));
    }

    // 6. Append the inactive-program rows.  No discrepancy auditing (the
    // operator's whole point in checking this section is "did they pay
    // yet", not comparing local vs LA numbers) — but we still attach LA's
    // outstanding balance so the card can show a total amount due.
    for (const auto& m : inactiveRows) {
        json row = json::object();
        row["personId"]         = m.personId;
        row["laUserId"]         = m.laUserId;
        row["laRegistrationId"] = m.laRegistrationId ? json(m.laRegistrationId) : json(nullptr);
        row["firstName"]     = m.firstName;
        row["lastName"]      = m.lastName;
        row["dob"]           = m.dob.empty()   ? json(nullptr) : json(m.dob);
        row["email"]         = m.email.empty() ? json(nullptr) : json(m.email);
        row["phone"]         = m.phone.empty() ? json(nullptr) : json(m.phone);
        row["phoneSms"]      = m.phoneSms;
        row["phoneCall"]     = m.phoneCall;
        row["laRegisteredAt"] = m.laRegisteredAt.empty() ? json(nullptr) : json(m.laRegisteredAt);
        row["status"]        = m.status;
        row["monthsOverdue"] = (m.monthsOverdue < 0) ? json(nullptr) : json(m.monthsOverdue);
        row["totalPaid"]     = m.totalPaid;
        row["totalRefunded"] = m.totalRefunded;
        row["txnCount"]      = m.txnCount;
        row["firstPaidAt"]   = m.firstPaidAt.empty() ? json(nullptr) : json(m.firstPaidAt);
        row["lastPaidAt"]    = m.lastPaidAt.empty()  ? json(nullptr) : json(m.lastPaidAt);
        row["lastAmount"]    = m.lastAmount;
        row["daysOverdue"]   = m.daysOverdue;
        row["nextDueAt"]     = m.nextDueAt.empty()     ? json(nullptr) : json(m.nextDueAt);
        row["nextDueSource"] = m.nextDueSource.empty() ? json(nullptr) : json(m.nextDueSource);
        row["finalNotice"]   = m.finalNotice;
        row["upcomingDueAt"] = m.upcomingDueAt.empty() ? json(nullptr) : json(m.upcomingDueAt);
        row["discrepancy"]   = json(nullptr);
        row["variant"]       = "inactive";

        if (laReachableInactive && m.laRegistrationId != 0) {
            auto it = laPaymentsInactive.find(m.laRegistrationId);
            if (it != laPaymentsInactive.end()) {
                const auto& la = it->second;
                row["laAmountPaid"]         = la.amountPaid;
                row["laOutstandingBalance"] = la.outstanding;
                row["laPaymentStatus"]      = la.paymentStatus.empty()
                                              ? json(nullptr)
                                              : json(la.paymentStatus);
            }
        }

        json txns = json::array();
        for (const auto& t : m.recentTxns) {
            json j = json::object();
            j["transactionId"] = t.transactionId;
            j["amount"]        = t.amount;
            j["txnType"]       = t.txnType;
            j["paidAt"]        = t.paidAt.empty() ? json(nullptr) : json(t.paidAt);
            j["gateway"]       = t.gateway;
            txns.push_back(std::move(j));
        }
        row["recentTransactions"] = std::move(txns);
        // Budget-year payments for the month pills (owner 2026-11-11).
        json yearTxns = json::array();
        for (const auto& t : m.yearTxns) {
            yearTxns.push_back({{"transactionId", t.transactionId}, {"amount", t.amount}, {"txnType", t.txnType},
                                {"paidAt", t.paidAt.empty() ? json(nullptr) : json(t.paidAt)}, {"gateway", t.gateway}, {"cleared", t.cleared}});
        }
        row["yearTransactions"] = std::move(yearTxns);
        members.push_back(std::move(row));
    }

    mark("serialise");
    // The active club's name (e.g. "Lighthouse Men's Club 1893 Soccer
    // Membership") is what belongs in member-facing text even for
    // inactive-section rows — it's their real, recognized club
    // membership that's paused, not the internal "Inactive" bucket.
    const std::string programName = payments_->programName(programId);
    for (auto& row : members) row["programName"] = programName;

    // Dues-notice tally per channel (pay_reminder_log, written by the
    // ✉️ / 💬 buttons on this screen and the roster PAY buttons).  Owner
    // 2026-09-22: "tally them separately in db and on button so I can see
    // I sent 2 emails and no response yet, let me try a text".  Non-fatal:
    // the screen still renders without the counts.
    try {
        std::vector<long long> uids;
        for (const auto& row : members) {
            if (row.contains("laUserId") && row["laUserId"].is_number_integer()) {
                const long long uid = row["laUserId"].get<long long>();
                if (uid > 0) uids.push_back(uid);
            }
        }
        PayReminderLog log;
        const PayReminderLog::Map tally = log.latestFor(uids);
        for (auto& row : members) {
            json t = {{"sms",   {{"count", 0}, {"lastAt", nullptr}}},
                      {"email", {{"count", 0}, {"lastAt", nullptr}}}};
            if (row.contains("laUserId") && row["laUserId"].is_number_integer()) {
                auto it = tally.find(std::to_string(row["laUserId"].get<long long>()));
                if (it != tally.end()) {
                    t["sms"]["count"]    = it->second.smsCount;
                    t["sms"]["lastAt"]   = it->second.smsAtIso.empty()   ? json(nullptr) : json(it->second.smsAtIso);
                    t["email"]["count"]  = it->second.emailCount;
                    t["email"]["lastAt"] = it->second.emailAtIso.empty() ? json(nullptr) : json(it->second.emailAtIso);
                }
            }
            row["payReminders"] = std::move(t);
        }
    } catch (const std::exception& e) {
        std::cerr << "[PaymentsController] pay_reminder_log tally failed: " << e.what() << std::endl;
    }

    mark("tally");
    // RSVP + attendance trail per person (fh_event_rsvps /
    // fh_event_attendance via PersonActivity).  Owner 2026-09-24: "show
    // some attendance and rsvp data so we can see if the player is a
    // ghost and over due and maybe just drop them ... like last rsvp and
    // last attended event".  Non-fatal like the tally above: a failure
    // leaves `activity` null and the card just omits the line.
    try {
        std::vector<int> pids;
        for (const auto& row : members) {
            if (row.contains("personId") && row["personId"].is_number_integer()) {
                const int pid = row["personId"].get<int>();
                if (pid > 0) pids.push_back(pid);
            }
        }
        PersonActivity activity;
        const int windowDays = 30;
        const PersonActivity::Map trail = activity.latestFor(pids, windowDays);
        auto refJson = [](const PersonActivity::EventRef& e) -> json {
            if (!e.present()) return json(nullptr);
            return json{{"status",       e.status},
                        {"at",           e.atIso.empty()         ? json(nullptr) : json(e.atIso)},
                        {"eventKind",    e.eventKind.empty()     ? json(nullptr) : json(e.eventKind)},
                        {"eventStartAt", e.eventStartIso.empty() ? json(nullptr) : json(e.eventStartIso)},
                        {"opponent",     e.opponent.empty()      ? json(nullptr) : json(e.opponent)}};
        };
        for (auto& row : members) {
            json a = {{"windowDays",    windowDays},
                      {"lastRsvp",      nullptr},
                      {"lastAttended",  nullptr},
                      {"lastMarked",    nullptr},
                      {"rsvpYes30",     0}, {"rsvpNo30", 0}, {"rsvpTotal", 0},
                      {"attended30",    0}, {"absent30", 0}, {"attendedTotal", 0}};
            if (row.contains("personId") && row["personId"].is_number_integer()) {
                auto it = trail.find(row["personId"].get<int>());
                if (it != trail.end()) {
                    const auto& s = it->second;
                    a["lastRsvp"]      = refJson(s.lastRsvp);
                    a["lastAttended"]  = refJson(s.lastAttended);
                    a["lastMarked"]    = refJson(s.lastMarked);
                    a["rsvpYes30"]     = s.rsvpYes30;
                    a["rsvpNo30"]      = s.rsvpNo30;
                    a["rsvpTotal"]     = s.rsvpTotal;
                    a["attended30"]    = s.attended30;
                    a["absent30"]      = s.absent30;
                    a["attendedTotal"] = s.attendedTotal;
                }
            }
            row["activity"] = std::move(a);
        }
    } catch (const std::exception& e) {
        std::cerr << "[PaymentsController] person activity roll-up failed: " << e.what() << std::endl;
    }

    mark("activity");
    // Fines by month (fine_policies / fh_person_fines, migration 460).
    // Owner 2026-09-27: "a fines part to financial ... next to pro rate
    // ... last 3 months ... each in a box".  Only people on a team whose
    // section has a rate in force get an object (Mens today); everyone
    // else is null and the card shows nothing.  Non-fatal like the two
    // roll-ups above.
    try {
        std::vector<int> pids;
        for (const auto& row : members) {
            if (row.contains("personId") && row["personId"].is_number_integer()) {
                const int pid = row["personId"].get<int>();
                if (pid > 0) pids.push_back(pid);
            }
        }
        PersonFines fines;
        const PersonFines::Map byPerson = fines.monthsFor(pids, 3);
        for (auto& row : members) {
            row["fines"] = nullptr;
            if (row.contains("personId") && row["personId"].is_number_integer()) {
                auto it = byPerson.find(row["personId"].get<int>());
                if (it != byPerson.end()) row["fines"] = it->second;
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[PaymentsController] person fines roll-up failed: " << e.what() << std::endl;
    }

    mark("fines");
    // duesSelection: the alternate-on-balance rule covers this member
    // (fh_dues_selection_policy, mig 1149 — Men today), so the dues
    // notice speaks of selection for starters/bench, never a ban or
    // practice (owner 2026-11-06: "its a soft cut").  Non-fatal: false.
    try {
        std::string ids;
        for (const auto& row : members) {
            if (row.contains("personId") && row["personId"].is_number_integer() && row["personId"].get<int>() > 0) {
                if (!ids.empty()) ids += ",";
                ids += std::to_string(row["personId"].get<int>());
            }
        }
        std::unordered_map<int, bool> sel;
        // volunteerOffer (mig 1222): "Monday, Wednesday or Friday, 5–7 PM"
        // when he could volunteer instead — the dues notice's {volunteer}
        // line; null drops it.
        std::unordered_map<int, std::string> vol;
        if (!ids.empty()) {
            for (const auto& r : Database::getInstance()->query(
                     // The days text depends only on the person's sections
                     // (~120 ms a call: it reads the practice calendar per
                     // shift), so it is built once per section set — Men's
                     // 13 offers were 1.6 s of the tab (11/16).
                     "WITH m AS ("
                     "  SELECT p, fh_dues_selection_policy(p) AS sel, fh_volunteer_offer(p) AS offer,"
                     "         ARRAY(SELECT x FROM fh_volunteer_sections(p) x ORDER BY x) AS secs"
                     "    FROM unnest(ARRAY[" + ids + "]::int[]) AS p),"
                     " d AS (SELECT secs, fh_volunteer_days_text(min(p)) AS txt FROM m WHERE offer GROUP BY secs) "
                     "SELECT m.p AS person_id, m.sel, CASE WHEN m.offer THEN d.txt END AS vol "
                     "  FROM m LEFT JOIN d ON d.secs = m.secs")) {
                sel[r["person_id"].as<int>()] = r["sel"].as<bool>();
                if (!r["vol"].is_null()) vol[r["person_id"].as<int>()] = r["vol"].c_str();
            }
        }
        for (auto& row : members) {
            bool v = false;
            json offer = nullptr;
            if (row.contains("personId") && row["personId"].is_number_integer()) {
                auto it = sel.find(row["personId"].get<int>());
                if (it != sel.end()) v = it->second;
                auto vt = vol.find(row["personId"].get<int>());
                if (vt != vol.end()) offer = vt->second;
            }
            row["duesSelection"] = v;
            row["volunteerOffer"] = offer;
        }
    } catch (const std::exception& e) {
        std::cerr << "[PaymentsController] dues selection policy failed: " << e.what() << std::endl;
    }

    json out = json::object();
    out["program"]        = programKey;
    out["programId"]      = programId;
    out["programName"]    = programName;
    out["total"]          = members.size();
    out["inactiveCount"]  = inactiveRows.size();
    mark("selection");
    // First day of the current budget year (budget_years, Aug 1): where
    // the #payments month pills start.
    out["budgetYearStart"] = nullptr;
    try {
        auto by = Database::getInstance()->query(
            "SELECT TO_CHAR(starts_on, 'YYYY-MM-DD') AS d FROM budget_years "
            " WHERE starts_on <= CURRENT_DATE AND ends_on >= CURRENT_DATE ORDER BY starts_on DESC LIMIT 1");
        if (!by.empty() && !by[0]["d"].is_null()) out["budgetYearStart"] = by[0]["d"].c_str();
    } catch (const std::exception& e) {
        std::cerr << "PaymentsController: budget year lookup failed: " << e.what() << std::endl;
    }
    out["counts"]      = {
        {"current",     cCurrent},
        {"behind",      cBehind},
        {"overdue",     cOverdue},
        {"never",       cNever},
        {"volunteer",   cVolunteer},
        {"scholarship", cScholarship},
        {"injured",     cInjured},
        {"finalNotice", cFinalNotice},
    };
    out["needsAttention"] = cNever + cOverdue;  // headline number for the badge
    out["reconciliation"] = {
        {"laReachable", laReachable},
        {"checked",     laReachable ? static_cast<int>(rows.size()) : 0},
        {"mismatches",  std::move(mismatches)},
    };
    out["members"]     = std::move(members);
    mark("rest");
    { std::string dumped = out.dump(); mark("dump");
      std::cerr << "[payments members " << programKey << "]" << stageLog.str() << " total="
                << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tStage0).count()
                << "ms bytes=" << dumped.size() << std::endl;
      return Response(HttpStatus::OK, std::move(dumped)); }
}

// ────────────────────────────────────────────────────────────────────────
// POST /api/payments/members/:regId/next-due
//
// Operator picks a Friday from the dropdown on a payments card; we
// write it to person_la_memberships.next_due_at, stamped as
// next_due_source='operator_override'.  The next GET /members request
// will read this back and reflect it in the badge / dropdown state.
//
// Body:   {"nextDueAt":"YYYY-MM-DD","note":"optional"}
// Path:   :regId is la_registration_id (numeric).
// ────────────────────────────────────────────────────────────────────────
Response PaymentsController::handleSetNextDue(const Request& request) {
    // Extract regId from path.  Route pattern:
    //   /api/payments/members/:regId/next-due
    static const std::regex pathRe(R"(/api/payments/members/([0-9]+)/next-due)");
    std::smatch mm;
    const std::string& path = request.getPath();
    if (!std::regex_search(path, mm, pathRe)) {
        return badRequest("invalid registration id in path");
    }
    long long regId = 0;
    try { regId = std::stoll(mm[1].str()); } catch (...) { regId = 0; }
    if (regId <= 0) return badRequest("invalid registration id");

    // Parse body.
    std::string iso;
    std::string note;
    try {
        auto j = json::parse(request.getBody());
        if (j.contains("nextDueAt") && j["nextDueAt"].is_string()) {
            iso = j["nextDueAt"].get<std::string>();
        }
        if (j.contains("note") && j["note"].is_string()) {
            note = j["note"].get<std::string>();
        }
    } catch (const std::exception& e) {
        return badRequest(std::string("invalid JSON body: ") + e.what());
    }
    if (iso.empty()) return badRequest("nextDueAt is required");

    // Basic sanity: accept YYYY-MM-DD or ISO-8601 with time.  Reject
    // anything obviously non-date so we don't hand garbage to postgres.
    static const std::regex isoRe(
        R"(^\d{4}-\d{2}-\d{2}(?:[T ]\d{2}:\d{2}(:\d{2}(\.\d+)?)?(Z|[+-]\d{2}:?\d{2})?)?$)");
    if (!std::regex_match(iso, isoRe)) {
        return badRequest("nextDueAt must be YYYY-MM-DD or ISO-8601");
    }

    try {
        bool ok = payments_->setOperatorNextDueByRegistration(regId, iso, note);
        if (!ok) {
            return errorResponse(HttpStatus::NOT_FOUND,
                                 "no open membership found for that registration id");
        }
    } catch (const std::exception& e) {
        return internalErr(std::string("Failed to set next due: ") + e.what());
    }

    json out = json::object();
    out["ok"]               = true;
    out["laRegistrationId"] = regId;
    out["nextDueAt"]        = iso;
    out["nextDueSource"]    = "operator_override";
    return Response(HttpStatus::OK, out.dump());
}

// GET /api/payments/overview — see PaymentsOverview.h for the shape.
Response PaymentsController::handleOverview(const Request&) {
    try {
        return Response(HttpStatus::OK, PaymentsOverview::build(WelcomeLog::kLighthouseClubId).dump());
    } catch (const std::exception& e) {
        std::cerr << "[payments overview] " << e.what() << std::endl;
        return internalErr(e.what());
    }
}

// Per person: the RSVP / attendance trail (PersonActivity, the #payments
// card's line) and the dues standing — balance (fh_dues_balance_usd: $0
// for volunteers / dues-waiving injuries), why it is free, months behind
// at the policy's monthly rate, and whether they hold a live membership.
Response PaymentsController::handleStanding(const Request& request) {
    std::vector<int> pids;
    {
        std::stringstream ss(request.getQueryParam("person_ids"));
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            try { const int v = std::stoi(tok); if (v > 0) pids.push_back(v); } catch (...) {}
        }
    }
    if (pids.empty()) return Response(HttpStatus::OK, json{{"people", json::object()}}.dump());
    if (pids.size() > 1500) return badRequest("too many person_ids");
    // The league form sheets (mig 1540: APSL registration — 📎 docs
    // uploaded): re-read at most every 5 min, on the card load itself
    // (owner 11/19 "read on load of admin of teams page, rosters page,
    // game event pages").
    LeagueFormSync::refreshIfStale(5);
    try {
        std::string arr = "{";
        for (size_t i = 0; i < pids.size(); ++i) arr += (i ? "," : "") + std::to_string(pids[i]);
        arr += "}";

        json people = json::object();
        auto* db = Database::getInstance();
        for (const auto& r : db->query(R"SQL(
            SELECT p.id, p.la_user_id,
                   fh_dues_balance_usd(p.id)::float8 AS balance,
                   COALESCE(fh_dues_free_reason(p.id), '') AS free_reason,
                   EXISTS (SELECT 1 FROM person_la_memberships m
                             JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
                            WHERE m.person_id = p.id AND m.ended_at IS NULL
                              AND lp.variant IN ('active', 'inactive') AND lp.is_membership) AS member,   -- mig 4153
                   (SELECT d.monthly_dues_usd::float8 FROM dues_policies d
                     WHERE d.club_id = $2::int AND d.club_section_id IS NULL AND d.effective_from <= now()
                     ORDER BY d.effective_from DESC LIMIT 1) AS monthly,
                   -- 💤 Inactive (Team pill, mig 945): 💤 on some live spot
                   -- and playing on none — billed, never fined or reminded.
                   (EXISTS (SELECT 1 FROM team_persons tp JOIN squad_statuses ss ON ss.id = tp.squad_status_id
                             WHERE tp.person_id = p.id AND tp.removed_at IS NULL AND ss.code = 'inactive')
                    AND NOT EXISTS (SELECT 1 FROM team_persons tp
                                     WHERE tp.person_id = p.id AND tp.removed_at IS NULL
                                       AND tp.squad_status_id IS NULL AND NOT tp.invite_only)) AS inactive,
                   -- NEEDS ONBOARD on #teams' Team pill (owner 2026-11-03): has he
                   -- (or his parent) ever answered an RSVP himself?  Standing
                   -- defaults and admin overrides don't count.
                   EXISTS (SELECT 1 FROM fh_event_rsvps r
                            WHERE r.person_id = p.id AND r.created_via = 'manual') AS answered,
                   -- The box's RSVP colour (owner 11/19: green ≤ 7 days,
                   -- yellow ≤ 14, red past 14): his own newest answer.
                   (SELECT to_char(max(r.responded_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"')
                      FROM fh_event_rsvps r
                     WHERE r.person_id = p.id AND r.created_via = 'manual') AS last_answered_at,
                   (SELECT CASE WHEN max(r.responded_at) >= now() - make_interval(days => bp.green_days)  THEN 'green'
                                WHEN max(r.responded_at) >= now() - make_interval(days => bp.yellow_days) THEN 'yellow'
                                ELSE 'red' END
                      FROM fh_event_rsvps r, rsvp_box_policy bp
                     WHERE r.person_id = p.id AND r.created_via = 'manual'
                     GROUP BY bp.green_days, bp.yellow_days) AS rsvp_box,
                   -- 🤝 Committed tiebreak + the box's P3 (owner 11/19
                   -- "commited should also factor in number of practices
                   -- attended in last 2 weeks"): present / late marks on
                   -- practices that started in the policy window.
                   -- Only practices of a team he is ON (a coach's youth
                   -- practices don't count: Luke read 14 in 14 days).
                   (SELECT count(DISTINCT a.fh_event_id) FROM fh_event_attendance a
                      JOIN fh_events e ON e.id = a.fh_event_id AND e.kind = 'practice'
                      JOIN gcal_events ge ON ge.id = e.gcal_event_id
                     CROSS JOIN rsvp_box_policy bp
                     WHERE a.person_id = p.id AND a.status IN ('present', 'late')
                       AND ge.starts_at <= now()
                       AND ge.starts_at >= now() - make_interval(days => bp.practice_days)
                       AND EXISTS (SELECT 1 FROM fh_event_teams et
                                     JOIN team_persons tp ON tp.team_id = et.team_id AND tp.person_id = a.person_id AND tp.removed_at IS NULL
                                    WHERE et.fh_event_id = e.id)) AS practices_recent,
                   (SELECT practice_days FROM rsvp_box_policy) AS practice_days,
                   -- R:27 on the card (owner 2026-11-04): every RSVP on
                   -- record for him, games and practices.
                   (SELECT count(*) FROM fh_event_rsvps r WHERE r.person_id = p.id) AS rsvp_total,
                   -- The box's last payment (owner 11/19 "show the date of
                   -- last payment even when money is owed … last time a
                   -- payment went through"): newest money-in transaction on
                   -- ANY of his LA accounts or registrations, not just the
                   -- current one (Marco: nothing on his club reg since 8/8,
                   -- last paid 6/5 on Spring 2026).
                   to_char(lp.paid_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS last_paid_at,
                   lp.amount::float8 AS last_paid_amount
              FROM persons p
              LEFT JOIN LATERAL (
                SELECT t.paid_at, (SELECT sum(i.amount) FROM person_payments i WHERE i.la_transaction_id = t.la_transaction_id) AS amount
                  FROM (SELECT pp.la_transaction_id, pp.paid_at FROM person_payments pp
                         WHERE pp.txn_type IN ('Charge', 'Offline Payment', 'Bank')
                           AND pp.la_user_id::text IN (SELECT p.la_user_id::text
                                                        UNION SELECT u.la_user_id FROM person_la_user_ids u WHERE u.person_id = p.id)
                        UNION ALL
                        SELECT pp.la_transaction_id, pp.paid_at FROM person_payments pp
                         WHERE pp.txn_type IN ('Charge', 'Offline Payment', 'Bank')
                           AND pp.la_registration_id IN (SELECT m.la_registration_id FROM person_la_memberships m
                                                          WHERE m.person_id = p.id AND m.la_registration_id IS NOT NULL)) t
                 ORDER BY t.paid_at DESC LIMIT 1) lp ON true
             WHERE p.id = ANY($1::int[]))SQL", {arr, std::to_string(WelcomeLog::kLighthouseClubId)})) {
            const double bal = r["balance"].is_null() ? 0.0 : r["balance"].as<double>();
            const double monthly = r["monthly"].is_null() ? 0.0 : r["monthly"].as<double>();
            people[r["id"].c_str()] = {
                {"dues", {{"balance", bal},
                          {"free_reason", r["free_reason"].c_str()},
                          {"member", r["member"].as<bool>()},
                          {"months_behind", (monthly > 0 && bal > 0) ? (int)std::ceil(bal / monthly - 1e-9) : 0}}},
                {"inactive", r["inactive"].as<bool>()},
                {"answered", r["answered"].as<bool>()},
                {"lastPaidAt", r["last_paid_at"].is_null() ? json(nullptr) : json(r["last_paid_at"].c_str())},
                {"lastPaidAmount", r["last_paid_amount"].is_null() ? json(nullptr) : json(r["last_paid_amount"].as<double>())},
                {"practicesRecent", r["practices_recent"].as<long long>()},
                {"practiceDays", r["practice_days"].is_null() ? 14 : r["practice_days"].as<int>()},
                {"rsvpBox", r["rsvp_box"].is_null() ? std::string("red") : std::string(r["rsvp_box"].c_str())},
                {"lastAnsweredAt", r["last_answered_at"].is_null() ? json(nullptr) : json(r["last_answered_at"].c_str())},
                {"rsvpTotal", r["rsvp_total"].as<long long>()},
                // The dues pill opens his LeagueApps member page (owner
                // 11/5: run his card from any player card).
                {"laUserId", r["la_user_id"].is_null() ? json(nullptr) : json(r["la_user_id"].c_str())},
                {"activity", nullptr},
                {"rosters", json::array()}};
        }

        // Tuition card roster pills (mig 1221, owner 11/10: "APSL Active,
        // APSL Inactive, APSL OFFICIAL, LIGA 1 OFFICIAL"): one entry per
        // team — his live team status (squad status, or active) and
        // whether the league's own list (official_roster_seen) has him.
        // Teams with on_tuition_card off (Cup mirror, pools) are skipped.
        for (const auto& r : db->query(R"SQL(
            WITH st AS (
              SELECT tp.person_id, tp.team_id,
                     CASE WHEN ss.code IS NOT NULL THEN ss.code
                          WHEN tp.invite_only THEN 'call_in'
                          ELSE 'active' END AS status
                FROM team_persons tp
                LEFT JOIN squad_statuses ss ON ss.id = tp.squad_status_id
               WHERE tp.person_id = ANY($1::int[]) AND tp.removed_at IS NULL
            ), off AS (
              SELECT DISTINCT ON (s.person_id, src.team_id)
                     s.person_id, src.team_id,
                     concat_ws(' ', src.league_label, src.section_label) AS list,
                     src.last_fetched_at
                FROM official_roster_seen s
                JOIN official_roster_sources src ON src.id = s.source_id AND src.is_active
               WHERE s.person_id = ANY($1::int[])
               ORDER BY s.person_id, src.team_id, src.last_fetched_at DESC NULLS LAST
            )
            SELECT COALESCE(st.person_id, off.person_id) AS person_id,
                   t.id AS team_id,
                   -- full label: ❄️ U8 (winter) and ⚽ U8 (fall) differ only by it
                   COALESCE(NULLIF(t.label, ''), t.name) AS team,
                   st.status,
                   off.list AS official_list,
                   to_char(off.last_fetched_at AT TIME ZONE 'America/New_York', 'FMMM/FMDD') AS official_at
              FROM st
              FULL JOIN off ON off.person_id = st.person_id AND off.team_id = st.team_id
              JOIN teams t ON t.id = COALESCE(st.team_id, off.team_id)
             WHERE t.on_tuition_card AND t.is_active AND t.board_archived_at IS NULL
             ORDER BY 1, t.club_section_id NULLS LAST, t.board_sort_order NULLS LAST, t.id)SQL", {arr})) {
            auto it = people.find(r["person_id"].c_str());
            if (it == people.end()) continue;
            (*it)["rosters"].push_back({
                {"teamId",       r["team_id"].as<long long>()},
                {"team",         r["team"].c_str()},
                {"status",       r["status"].is_null() ? json(nullptr) : json(r["status"].c_str())},
                {"official",     !r["official_list"].is_null()},
                {"officialList", r["official_list"].is_null() ? json(nullptr) : json(r["official_list"].c_str())},
                {"officialAt",   r["official_at"].is_null() ? json(nullptr) : json(r["official_at"].c_str())}});
        }

        // League registrations (mig 1518/1519, owner 11/19 "we also need
        // to know if they … filled [the] form … so if we call them back up
        // the commish can just add them"): ✅ per league he registered
        // with this season, ❌ for a shows_missing league (CASA) when he is
        // on a team of that league's section and never registered.
        for (auto it = people.begin(); it != people.end(); ++it) it.value()["registrations"] = json::array();
        for (const auto& r : db->query(R"SQL(
            WITH lg AS (
              SELECT DISTINCT ON (s.league_id) s.league_id, s.season, s.league_label AS league,
                     t.club_section_id, COALESCE(f.shows_missing, false) AS shows_missing
                FROM official_roster_sources s
                JOIN teams t ON t.id = s.team_id
                LEFT JOIN league_registration_forms f ON f.league_label = s.league_label
               WHERE s.is_active AND s.league_id IS NOT NULL
               ORDER BY s.league_id, length(s.league_label), s.id
            ), lgx AS (
              -- mig 1540: ❌ for the league's own teams only (APSL 35/938),
              -- and how the league's form sheet read last went.
              SELECT lg.*,
                     COALESCE((SELECT bool_or(f.missing_on_league_teams) FROM official_roster_sources s2
                                 JOIN league_registration_forms f ON f.league_label = s2.league_label
                                WHERE s2.league_id = lg.league_id AND s2.is_active), false) AS missing_on_teams,
                     COALESCE((SELECT array_to_json(array_agg(DISTINCT s6.team_id ORDER BY s6.team_id))::text
                                 FROM official_roster_sources s6
                                WHERE s6.league_id = lg.league_id AND s6.is_active AND s6.system <> 'club_file'), '[]') AS team_ids,
                     fs.id IS NOT NULL AS form_sheet,
                     fs.last_fetch_ok AS form_ok,
                     to_char(fs.last_fetched_at AT TIME ZONE 'America/New_York', 'FMMM/FMDD FMHH12:MIam') AS form_at
                FROM lg
                LEFT JOIN league_form_sheets fs
                       ON fs.league_id = lg.league_id AND fs.season = lg.season AND fs.is_active
            )
            SELECT p.pid AS person_id, lg.league, r.source,
                   to_char(r.registered_at AT TIME ZONE 'America/New_York', 'FMMM/FMDD') AS at,
                   EXISTS (SELECT 1 FROM official_roster_sources s3
                             JOIN official_roster_names n ON n.source_id = s3.id
                            WHERE s3.league_id = lg.league_id AND s3.is_active AND s3.system <> 'club_file'
                              AND n.person_id = p.pid) AS on_list,
                   EXISTS (SELECT 1 FROM official_roster_sources s4
                             JOIN team_persons tp ON tp.team_id = s4.team_id
                            WHERE s4.league_id = lg.league_id AND s4.is_active
                              AND tp.person_id = p.pid AND tp.removed_at IS NULL) AS on_league_team,
                   lg.team_ids, lg.form_sheet, lg.form_ok, lg.form_at
              FROM unnest($1::int[]) AS p(pid)
              CROSS JOIN lgx lg
              LEFT JOIN league_registrations r
                     ON r.person_id = p.pid AND r.league_id = lg.league_id AND r.season = lg.season
             WHERE r.person_id IS NOT NULL
                OR (lg.shows_missing AND EXISTS (
                      SELECT 1 FROM team_persons tp JOIN teams t ON t.id = tp.team_id
                       WHERE tp.person_id = p.pid AND tp.removed_at IS NULL AND t.is_active
                         AND t.club_section_id = lg.club_section_id))
                OR (lg.missing_on_teams AND EXISTS (
                      SELECT 1 FROM official_roster_sources s5
                        JOIN team_persons tp ON tp.team_id = s5.team_id
                       WHERE s5.league_id = lg.league_id AND s5.is_active
                         AND tp.person_id = p.pid AND tp.removed_at IS NULL))
             ORDER BY 1, lg.league_id DESC)SQL", {arr})) {
            auto it = people.find(r["person_id"].c_str());
            if (it == people.end()) continue;
            (*it)["registrations"].push_back({
                {"league", r["league"].c_str()},
                {"registered", !r["source"].is_null()},
                {"source", r["source"].is_null() ? json(nullptr) : json(r["source"].c_str())},
                {"at", r["at"].is_null() ? json(nullptr) : json(r["at"].c_str())},
                // mig 1540: 📎 docs / ❌ flag only while off the league's
                // lists; formOk false = the form sheet's last read failed.
                {"onList", r["on_list"].as<bool>()},
                {"onLeagueTeam", r["on_league_team"].as<bool>()},
                // The league's teams (#teams box: DOCS on that team's card).
                {"teamIds", json::parse(r["team_ids"].c_str())},
                {"formSheet", r["form_sheet"].as<bool>()},
                {"formOk", r["form_ok"].is_null() ? json(nullptr) : json(r["form_ok"].as<bool>())},
                {"formAt", r["form_at"].is_null() ? json(nullptr) : json(r["form_at"].c_str())}});
        }

        const int windowDays = 30;
        PersonActivity activity;
        const PersonActivity::Map trail = activity.latestFor(pids, windowDays);
        auto refJson = [](const PersonActivity::EventRef& e) -> json {
            if (!e.present()) return json(nullptr);
            return json{{"status",       e.status},
                        {"at",           e.atIso.empty()         ? json(nullptr) : json(e.atIso)},
                        {"eventKind",    e.eventKind.empty()     ? json(nullptr) : json(e.eventKind)},
                        {"eventStartAt", e.eventStartIso.empty() ? json(nullptr) : json(e.eventStartIso)},
                        {"opponent",     e.opponent.empty()      ? json(nullptr) : json(e.opponent)}};
        };
        for (auto it = people.begin(); it != people.end(); ++it) {
            json a = {{"windowDays", windowDays}, {"lastRsvp", nullptr}, {"lastAttended", nullptr}, {"lastMarked", nullptr},
                      {"rsvpYes30", 0}, {"rsvpNo30", 0}, {"attended30", 0}, {"absent30", 0}};
            auto t = trail.find(std::stoi(it.key()));
            if (t != trail.end()) {
                const auto& s = t->second;
                a["lastRsvp"] = refJson(s.lastRsvp);
                a["lastAttended"] = refJson(s.lastAttended);
                a["lastMarked"] = refJson(s.lastMarked);
                a["rsvpYes30"] = s.rsvpYes30; a["rsvpNo30"] = s.rsvpNo30;
                a["attended30"] = s.attended30; a["absent30"] = s.absent30;
            }
            it.value()["activity"] = std::move(a);
        }
        return Response(HttpStatus::OK, json{{"people", people}}.dump());
    } catch (const std::exception& e) {
        std::cerr << "[payments standing] " << e.what() << std::endl;
        return internalErr(e.what());
    }
}
