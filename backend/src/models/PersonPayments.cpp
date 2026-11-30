#include "PersonPayments.h"
#include "WelcomeLog.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <future>
#include <mutex>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include <pqxx/pqxx>

#include "../database/Database.h"
#include "../services/LeagueAppsService.h"
#include "../third_party/json.hpp"

using nlohmann::json;

namespace {

// Convert LA epoch-ms → ISO8601 UTC ("YYYY-MM-DD HH:MM:SS+00").  Postgres
// accepts this via a plain string parameter typed as TIMESTAMPTZ.
std::string epochMsToIso(long long ms) {
    std::time_t t = static_cast<std::time_t>(ms / 1000);
    std::tm tm{};
    if (gmtime_r(&t, &tm) == nullptr) return {};
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d+00",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec);
    return buf;
}

long long optLong(const json& rec, const char* key) {
    if (!rec.contains(key) || rec[key].is_null()) return 0;
    if (rec[key].is_number()) return rec[key].get<long long>();
    if (rec[key].is_string()) {
        try { return std::stoll(rec[key].get<std::string>()); }
        catch (const std::exception&) { return 0; }
    }
    return 0;
}

std::string optStr(const json& rec, const char* key) {
    if (!rec.contains(key) || rec[key].is_null()) return {};
    if (rec[key].is_string()) return rec[key].get<std::string>();
    if (rec[key].is_number()) return std::to_string(rec[key].get<double>());
    return {};
}

double optNum(const json& rec, const char* key) {
    if (!rec.contains(key) || rec[key].is_null()) return 0.0;
    if (rec[key].is_number()) return rec[key].get<double>();
    return 0.0;
}

} // namespace

PersonPayments::PersonPayments()
    : db_(Database::getInstance()) {}

PersonPayments::~PersonPayments() = default;

// Batched inside a single pqxx::work so a fresh backfill of ~50k rows doesn't
// spin up 50k separate round-trips.
//
// IMPORTANT: LA's transactions-2 feed returns one row per invoice line item,
// and a single Stripe charge covering N children shows up as N rows that all
// share the same top-level `id` but have distinct `transactionItemId` /
// `invoiceId` / `registrationId`.  The uniqueness key is therefore
// `transactionItemId` (the per-line-item identifier), NOT `id`.  Keying on
// `id` alone caused every-but-the-last line item to be overwritten on ON
// CONFLICT and dropped from the DB.
int PersonPayments::upsertRecords(const std::vector<json>& records) {
    int written = 0;
    {
        auto tx = db_->beginTransaction();
        static constexpr const char* kUpsertSql =
            "INSERT INTO person_payments "
            "  (la_transaction_item_id, la_transaction_id, la_user_id, "
            "   la_registration_id, la_program_id, la_invoice_id, txn_type, "
            "   amount, net_amount, gateway, paid_at, last_updated, "
            "   first_name, last_name, program_name, raw, "
            "   inserted_at, updated_at) "
            "VALUES ($1::bigint, $2::bigint, $3::bigint, "
            "        NULLIF($4,'')::bigint, "
            "        $5::bigint, "
            "        NULLIF($6,'')::bigint, "
            "        $7, $8::numeric, $9::numeric, $10, "
            "        $11::timestamptz, $12::timestamptz, "
            "        NULLIF($13,''), NULLIF($14,''), NULLIF($15,''), "
            "        $16::jsonb, NOW(), NOW()) "
            "ON CONFLICT (la_transaction_item_id) DO UPDATE SET "
            "  la_transaction_id  = EXCLUDED.la_transaction_id, "
            "  la_user_id         = EXCLUDED.la_user_id, "
            "  la_registration_id = EXCLUDED.la_registration_id, "
            "  la_program_id      = EXCLUDED.la_program_id, "
            "  la_invoice_id      = EXCLUDED.la_invoice_id, "
            "  txn_type           = EXCLUDED.txn_type, "
            "  amount             = EXCLUDED.amount, "
            "  net_amount         = EXCLUDED.net_amount, "
            "  gateway            = EXCLUDED.gateway, "
            "  paid_at            = EXCLUDED.paid_at, "
            "  last_updated       = EXCLUDED.last_updated, "
            "  first_name         = EXCLUDED.first_name, "
            "  last_name          = EXCLUDED.last_name, "
            "  program_name       = EXCLUDED.program_name, "
            "  raw                = EXCLUDED.raw, "
            "  updated_at         = NOW()";
        for (const auto& rec : records) {
            const long long txnId  = optLong(rec, "id");
            if (txnId == 0) continue;
            const long long itemId = optLong(rec, "transactionItemId");
            if (itemId == 0) {
                // Every real LA transaction carries a transactionItemId.
                // Skipping the row is safer than blowing up the whole
                // batch on a malformed record.
                std::cerr << "[PersonPayments] skipping txnId=" << txnId
                          << " (no transactionItemId in record)" << std::endl;
                continue;
            }
            const long long userId = optLong(rec, "userId");
            const long long regId  = optLong(rec, "registrationId");
            const long long progId = optLong(rec, "programId");
            const long long invId  = optLong(rec, "invoiceId");
            const std::string type = optStr(rec, "type");
            const double amount    = optNum(rec, "amount");
            const double netAmt    = optNum(rec, "netAmount");
            const std::string gw   = optStr(rec, "gateway");
            const long long paidMs = optLong(rec, "created_on");
            const long long luMs   = optLong(rec, "lastUpdated");
            const std::string fn   = optStr(rec, "firstName");
            const std::string ln   = optStr(rec, "lastName");
            const std::string pn   = optStr(rec, "programName");
            try {
                tx->exec_params(kUpsertSql,
                    itemId,
                    txnId,
                    userId,
                    regId  == 0 ? std::string{} : std::to_string(regId),
                    progId,
                    invId  == 0 ? std::string{} : std::to_string(invId),
                    type,
                    amount,
                    netAmt,
                    gw,
                    epochMsToIso(paidMs),
                    epochMsToIso(luMs),
                    fn, ln, pn,
                    rec.dump());
                ++written;
            } catch (const std::exception& e) {
                std::cerr << "[PersonPayments] upsert failed itemId=" << itemId
                          << " txnId=" << txnId
                          << " userId=" << userId
                          << " program=" << progId
                          << ": " << e.what() << std::endl;
                // In pqxx a single failed statement aborts the transaction —
                // rethrow so the outer sync surfaces the error rather than
                // silently committing a partial batch.
                throw;
            }
        }
        db_->commit(tx);
    }
    return written;
}

// ── Reconcile (mig 1370) ───────────────────────────────────────────────────
// The cursor sync above only upserts, so a transaction LeagueApps deletes
// (a returned / failed ACH "Bank" row) stayed in person_payments for good and
// every money-in total counted it (11/10: 26 rows, $1,050, ~12% high). This
// re-pulls the feed from reconcile_from_ms, refreshes every row, and moves the
// rows LA no longer returns into person_payments_la_dropped.
namespace { constexpr int kReconcileHours = 6; }

int PersonPayments::reconcileFromLa(bool force, int minMinutes) {
    auto cur = db_->query(
        "SELECT reconcile_from_ms, "
        "       (last_reconciled_at IS NULL OR last_reconciled_at < now() - make_interval(mins => $1::int)) AS due, "
        "       now()::text AS started "
        "  FROM leagueapps_transaction_cursor WHERE scope = 'global'",
        {std::to_string(minMinutes > 0 ? minMinutes : kReconcileHours * 60)});
    if (cur.empty()) return -1;
    if (!force && !cur[0]["due"].as<bool>()) return -1;
    const long long fromMs = cur[0]["reconcile_from_ms"].as<long long>();
    const std::string started = cur[0]["started"].c_str();
    const auto markDone = [&] {
        db_->query("UPDATE leagueapps_transaction_cursor SET last_reconciled_at = now() WHERE scope = 'global'");
    };

    auto result = LeagueAppsService::getInstance().fetchTransactionsSince(fromMs, 0);
    const int refreshed = upsertRecords(result.records);
    if (!result.complete) {
        // Stopped at the page cap: what we have is not the whole feed, so
        // nothing can be judged missing. Try again next pass.
        std::cerr << "[PersonPayments::reconcile] pull stopped at the page cap after "
                  << result.records.size() << " records — refreshed " << refreshed
                  << ", dropped nothing" << std::endl;
        return -1;
    }

    std::string ids = "{";
    bool first = true;
    for (const auto& rec : result.records) {
        const long long itemId = optLong(rec, "transactionItemId");
        if (itemId == 0) continue;
        if (!first) ids += ',';
        ids += std::to_string(itemId);
        first = false;
    }
    ids += "}";

    // Judged = rows the pull should have returned: updated since the start,
    // and already here before the pull began (a row the cursor sync adds
    // mid-pull is not missing).
    static const std::string kMissing =
        " FROM person_payments p "
        "WHERE p.last_updated >= to_timestamp($1::bigint / 1000.0) "
        "  AND p.inserted_at < $2::timestamptz "
        "  AND NOT (p.la_transaction_item_id = ANY($3::bigint[]))";
    const std::vector<std::string> args = {std::to_string(fromMs), started, ids};
    auto counts = db_->query(
        "SELECT (SELECT COUNT(*) FROM person_payments p WHERE p.last_updated >= to_timestamp($1::bigint / 1000.0) "
        "          AND p.inserted_at < $2::timestamptz) AS judged, "
        "       (SELECT COUNT(*)" + kMissing + ") AS missing", args);
    const long long judged = counts[0]["judged"].as<long long>(), missing = counts[0]["missing"].as<long long>();

    // Guard: LA deletes a handful of rows, never a big share — a large gap
    // means a bad pull, and dropping on it would wipe real payments.
    const long long cap = std::max<long long>(10, judged / 20);
    if (missing > cap) {
        std::cerr << "[PersonPayments::reconcile] " << missing << " of " << judged
                  << " rows missing from LA (cap " << cap << ") — guard held, dropped nothing" << std::endl;
        markDone();
        return -1;
    }
    if (missing > 0) {
        auto tx = db_->beginTransaction();
        tx->exec_params("INSERT INTO person_payments_la_dropped (la_transaction_item_id, row_data) "
                        "SELECT p.la_transaction_item_id, to_jsonb(p)" + kMissing, args[0], args[1], args[2]);
        tx->exec_params("DELETE" + kMissing, args[0], args[1], args[2]);
        db_->commit(tx);
    }
    markDone();
    std::cerr << "[PersonPayments::reconcile] " << result.records.size() << " LA rows, refreshed "
              << refreshed << ", dropped " << missing << " of " << judged << std::endl;
    return static_cast<int>(missing);
}

// One LA transactions pull at a time, shared (11/16 #tuition load): the
// cursor is club-wide, so the four tabs opening together pulled the same
// page four times and raced each other's cursor writes.  A caller that
// arrives while a pull is running waits for it and gets its result.
int PersonPayments::syncFromLa() {
    static std::mutex mu;
    static std::shared_future<int> inflight;
    std::promise<int> mine;
    std::shared_future<int> shared;
    bool leader = false;
    {
        std::lock_guard<std::mutex> g(mu);
        if (inflight.valid() &&
            inflight.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            shared = inflight;
        } else {
            inflight = mine.get_future().share();
            leader = true;
        }
    }
    if (!leader) return shared.get();   // rethrows the leader's failure
    try {
        const int n = syncFromLaOnce();
        mine.set_value(n);
        return n;
    } catch (...) {
        mine.set_exception(std::current_exception());
        throw;
    }
}

int PersonPayments::syncFromLaOnce() {
    // 1. Read the global cursor.
    long long cursorLu = 0, cursorId = 0;
    {
        auto rows = db_->query(
            "SELECT last_updated_ms, last_id "
            "  FROM leagueapps_transaction_cursor "
            " WHERE scope = 'global' "
            " LIMIT 1"
        );
        if (rows.empty()) {
            // Row is seeded by migration 078, but be defensive.
            db_->query(
                "INSERT INTO leagueapps_transaction_cursor (scope) VALUES ('global') "
                "ON CONFLICT DO NOTHING"
            );
        } else {
            cursorLu = rows[0]["last_updated_ms"].is_null() ? 0
                     : rows[0]["last_updated_ms"].as<long long>();
            cursorId = rows[0]["last_id"].is_null() ? 0
                     : rows[0]["last_id"].as<long long>();
        }
    }

    // First-run guard: skip 4+ years of historical LA transactions from
    // defunct programs that we'll never render.  Seed the cursor to
    // 2026-01-01 UTC so first sync only pulls current-year data (~1 page
    // instead of 50).  Overrideable via LEAGUEAPPS_TRANSACTION_SYNC_FROM_MS.
    if (cursorLu == 0 && cursorId == 0) {
        const char* raw = std::getenv("LEAGUEAPPS_TRANSACTION_SYNC_FROM_MS");
        long long seed = 1735689600000LL;  // 2026-01-01T00:00:00Z
        if (raw && *raw) {
            try { seed = std::stoll(raw); }
            catch (const std::exception&) { /* keep default */ }
        }
        cursorLu = seed;
        std::cerr << "[PersonPayments] first-run: seeding cursor to "
                  << seed << " ms" << std::endl;
    }

    // 2. Fetch new transactions.
    auto result = LeagueAppsService::getInstance()
                    .fetchTransactionsSince(cursorLu, cursorId);
    if (result.records.empty()) {
        // Even if empty, advance the cursor so we don't refetch the tail
        // page repeatedly.
        db_->query(
            "UPDATE leagueapps_transaction_cursor "
            "   SET last_updated_ms = $1, last_id = $2, last_synced_at = NOW() "
            " WHERE scope = 'global'",
            {std::to_string(result.newLastUpdatedMs),
             std::to_string(result.newLastId)}
        );
        return 0;
    }

    // 3. UPSERT each transaction.
    const int written = upsertRecords(result.records);
    std::cerr << "[PersonPayments] synced " << written << " transactions "
              << "(cursor → " << result.newLastUpdatedMs << "/"
              << result.newLastId << ")" << std::endl;

    // 4. Advance cursor.
    db_->query(
        "UPDATE leagueapps_transaction_cursor "
        "   SET last_updated_ms = $1, last_id = $2, last_synced_at = NOW() "
        " WHERE scope = 'global'",
        {std::to_string(result.newLastUpdatedMs),
         std::to_string(result.newLastId)}
    );

    // 5. Payment-advance: recompute `next_due_at` on every open
    //    membership row whose next_due_at was NOT set by an operator
    //    override.  Uses the same math as the migration-117 backfill,
    //    so this is the ONE place the rule lives and it runs on every
    //    payment sync (i.e. every payments-screen load).
    //
    //    Rule (paraphrased user directive 2026-07-15):
    //      • Anchor = la_registered_at.
    //      • cycles_paid  = ROUND(sum(qualifying $) / monthly dues), min 0
    //                       (rate from dues_policies, migration 401).
    //      • next_due_at  = first_friday_of_month(anchor + (cycles_paid + 1) months).
    //    Any operator dropdown pick is preserved (source='operator_override').
    try {
        db_->query(
            "WITH sums AS ("
            "  SELECT m.id AS mid,"
            "         m.la_registered_at,"
            "         COALESCE(SUM("
            "             CASE WHEN pp.txn_type ILIKE 'REFUND%' THEN -pp.amount"
            "                  ELSE pp.amount END"
            "         ), 0)::numeric AS net_paid"
            "    FROM person_la_memberships m"
            "    LEFT JOIN person_payments pp"
            "      ON pp.la_registration_id = m.la_registration_id"
            "   WHERE m.ended_at IS NULL"
            "     AND m.la_registration_id IS NOT NULL"
            "     AND m.la_registered_at   IS NOT NULL"
            "     AND fh_la_program_is_membership(m.la_program_id)"   // no dues cycle for supporters (mig 4153)
            "     AND (m.next_due_source IS DISTINCT FROM 'operator_override'"
            "          OR m.next_due_at IS NULL)"
            "   GROUP BY m.id, m.la_registered_at"
            "),"
            "computed AS ("
            "  SELECT mid, la_registered_at,"
            "         GREATEST(0, ROUND(net_paid / fh_monthly_dues_usd($1::int))::int) AS cycles_paid"
            "    FROM sums"
            ")"
            "UPDATE person_la_memberships m"
            "   SET next_due_at         = (first_friday_of_month("
            "                                m.la_registered_at"
            "                                + ((c.cycles_paid + 1) * interval '1 month')"
            "                              ))::timestamptz,"
            "       next_due_source     = CASE"
            "         WHEN c.cycles_paid > 0 THEN 'payment_advance'"
            "         ELSE 'la_seed'"
            "       END,"
            "       next_due_updated_at = now()"
            "  FROM computed c"
            " WHERE c.mid = m.id"
            "   AND m.next_due_source IS DISTINCT FROM 'operator_override'",
            {std::to_string(WelcomeLog::kLighthouseClubId)}
        );
    } catch (const std::exception& e) {
        // Non-fatal — the sync itself succeeded; leave next_due_at
        // as-is and surface the error in logs.
        std::cerr << "[PersonPayments::syncFromLa] next_due_at recompute failed: "
                  << e.what() << std::endl;
    }

    return written;
}

std::unordered_map<std::string, PersonPayments::LastPayment>
PersonPayments::loadLastPositiveByProgram(long long programId) {
    std::unordered_map<std::string, LastPayment> out;
    // Refund / Partial Refund are excluded so a refund doesn't clear the
    // "last paid" state.  If accounting needs strict net-of-refunds later
    // we can layer it on.
    auto rows = db_->query(
        "SELECT DISTINCT ON (la_user_id) "
        "       la_user_id, amount, "
        "       TO_CHAR(paid_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS paid_iso, "
        "       txn_type "
        "  FROM person_payments "
        " WHERE la_program_id = $1 "
        "   AND txn_type IN ('Charge','Bank','Offline Payment') "
        "   AND amount > 0 "
        " ORDER BY la_user_id, paid_at DESC",
        {std::to_string(programId)}
    );
    out.reserve(rows.size());
    for (const auto& r : rows) {
        if (r["la_user_id"].is_null()) continue;
        LastPayment lp;
        lp.amount  = r["amount"].is_null()  ? 0.0 : r["amount"].as<double>();
        lp.paidAt  = r["paid_iso"].is_null() ? std::string{} : r["paid_iso"].c_str();
        lp.txnType = r["txn_type"].is_null() ? std::string{} : r["txn_type"].c_str();
        out.emplace(r["la_user_id"].c_str(), std::move(lp));
    }
    return out;
}

std::unordered_map<std::string, PersonPayments::LastPayment>
PersonPayments::loadLastPositiveByProgramByRegistration(long long programId) {
    std::unordered_map<std::string, LastPayment> out;
    auto rows = db_->query(
        "SELECT DISTINCT ON (la_registration_id) "
        "       la_registration_id, amount, "
        "       TO_CHAR(paid_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS paid_iso, "
        "       txn_type "
        "  FROM person_payments "
        " WHERE la_program_id = $1 "
        "   AND la_registration_id IS NOT NULL "
        "   AND txn_type IN ('Charge','Bank','Offline Payment') "
        "   AND amount > 0 "
        " ORDER BY la_registration_id, paid_at DESC",
        {std::to_string(programId)}
    );
    out.reserve(rows.size());
    for (const auto& r : rows) {
        if (r["la_registration_id"].is_null()) continue;
        LastPayment lp;
        lp.amount  = r["amount"].is_null()  ? 0.0 : r["amount"].as<double>();
        lp.paidAt  = r["paid_iso"].is_null() ? std::string{} : r["paid_iso"].c_str();
        lp.txnType = r["txn_type"].is_null() ? std::string{} : r["txn_type"].c_str();
        out.emplace(r["la_registration_id"].c_str(), std::move(lp));
    }
    return out;
}

std::unordered_map<std::string, std::vector<PersonPayments::LastPayment>>
PersonPayments::loadRecentByProgramByRegistration(long long programId, int limit) {
    std::unordered_map<std::string, std::vector<LastPayment>> out;
    if (limit <= 0) return out;
    // Newest-first per registration; caller slices to `limit` in C++.
    // Cheaper than a window function on a small table.
    auto rows = db_->query(
        "SELECT la_registration_id, amount, "
        "       TO_CHAR(paid_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS paid_iso, "
        "       txn_type "
        "  FROM person_payments "
        " WHERE la_program_id = $1 "
        "   AND la_registration_id IS NOT NULL "
        "   AND txn_type IN ('Charge','Bank','Offline Payment') "
        "   AND amount > 0 "
        " ORDER BY la_registration_id, paid_at DESC",
        {std::to_string(programId)}
    );
    for (const auto& r : rows) {
        if (r["la_registration_id"].is_null()) continue;
        std::string key = r["la_registration_id"].c_str();
        auto& bucket = out[key];
        if (static_cast<int>(bucket.size()) >= limit) continue;
        LastPayment lp;
        lp.amount  = r["amount"].is_null()  ? 0.0 : r["amount"].as<double>();
        lp.paidAt  = r["paid_iso"].is_null() ? std::string{} : r["paid_iso"].c_str();
        lp.txnType = r["txn_type"].is_null() ? std::string{} : r["txn_type"].c_str();
        bucket.push_back(std::move(lp));
    }
    return out;
}

std::vector<PersonPayments::PaymentRow>
PersonPayments::loadAllByProgram(long long programId) {
    std::vector<PaymentRow> out;
    // Full audit trail for the payments screen — no type filter, no
    // amount filter.  Refunds included.  Sort DESC so the newest activity
    // sits at the top of the table.
    auto rows = db_->query(
        "SELECT la_transaction_id, la_user_id, la_registration_id, la_invoice_id, "
        "       first_name, last_name, program_name, "
        "       amount, net_amount, gateway, txn_type, "
        "       TO_CHAR(paid_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS paid_iso "
        "  FROM person_payments "
        " WHERE la_program_id = $1 "
        " ORDER BY paid_at DESC, la_transaction_id DESC",
        {std::to_string(programId)}
    );
    out.reserve(rows.size());
    for (const auto& r : rows) {
        PaymentRow p;
        if (!r["la_transaction_id"].is_null())  p.transactionId  = r["la_transaction_id"].as<long long>();
        if (!r["la_user_id"].is_null())         p.userId         = r["la_user_id"].as<long long>();
        if (!r["la_registration_id"].is_null()) p.registrationId = r["la_registration_id"].as<long long>();
        if (!r["la_invoice_id"].is_null())      p.invoiceId      = r["la_invoice_id"].as<long long>();
        if (!r["first_name"].is_null())         p.firstName      = r["first_name"].c_str();
        if (!r["last_name"].is_null())          p.lastName       = r["last_name"].c_str();
        if (!r["program_name"].is_null())       p.programName    = r["program_name"].c_str();
        if (!r["amount"].is_null())             p.amount         = r["amount"].as<double>();
        if (!r["net_amount"].is_null()) {
            p.netAmount    = r["net_amount"].as<double>();
            p.hasNetAmount = true;
        }
        if (!r["gateway"].is_null())            p.gateway        = r["gateway"].c_str();
        if (!r["txn_type"].is_null())           p.txnType        = r["txn_type"].c_str();
        if (!r["paid_iso"].is_null())           p.paidAt          = r["paid_iso"].c_str();
        out.push_back(std::move(p));
    }
    return out;
}

// ──────────────────────────────────────────────────────────────────────────
// loadMembersForProgram
//
// Returns one row per person currently on the program (from
// person_la_memberships where ended_at IS NULL) joined with:
//   • lifetime aggregates from person_payments (totalPaid / totalRefunded
//     / txnCount / firstPaidAt / lastPaidAt / lastAmount)
//   • recent-window transactions = current calendar month + previous
//     calendar month, DESC by paid_at
//   • a computed `status` bucket for the operator's work queue
//
// Sort order: never-paid first (highest urgency), then oldest lastPaidAt
// first among those who've paid — i.e. the people who need action land
// at the top of the list.
//
// Join key: `la_registration_id` — the LA registration id uniquely
// identifies the (person, program) pair.  Both sides carry it:
//   • `person_payments.la_registration_id` — stored by the payments
//     upsert from each LA transaction's `registrationId` field.
//   • `person_la_memberships.la_registration_id` — populated by
//     PersonLinker::recordMembership from the LA registration record.
// We deliberately do NOT join by `la_user_id`, because for youth
// programs the transaction's userId is the PARENT (payer), which never
// matches the child's alias → child's membership row.
//
// persons.la_user_id is selected directly for display purposes only
// (drives the "open in LA" link).
// ──────────────────────────────────────────────────────────────────────────
std::vector<PersonPayments::MemberRow>
PersonPayments::loadMembersForProgram(long long programId) {
    std::vector<MemberRow> out;

    // One trip to Postgres.  Billing model (user directive 2026-07-03):
    //
    // Cycles run 15th → 14th (1st-Friday-of-month monthly fee).  When
    // today.day ≤ 14 we are still in the cycle that ends this-month-14;
    // when day ≥ 15 the new cycle [this-15, next-15) has begun.
    //
    //   cur_start  = day-15-00:00 of {prev month if today.day ≤ 14
    //                else this month}
    //   cur_end    = cur_start + 1 month  (exclusive)
    //   prev_start = cur_start - 1 month
    //
    // Each non-refund payment of $35+ has a "coverage window".  For a
    // payment of $A paid_at some time within cycle C, the window
    // covers cycles [C, C + ROUND($A / $35) - 1]  (min 1 cycle).  So:
    //   $35   →  1 month coverage
    //   $70   →  2 months
    //   $99   →  3 months  (the seasonal edge case — pay in May,
    //                        covers May/June/July)
    //   $105  →  3 months
    //   $140  →  4 months
    // Cycles below the payment cycle are never covered; cycles at or
    // after are covered up to the end of the run.
    //
    // Status:
    //   never   — no payments on record
    //   current — some coverage window includes cur_start
    //   behind  — not current, but a coverage window includes prev_start
    //   overdue — has paid at some point but nothing covers the last
    //             two cycles
    //
    // Payments below $35 still count towards totalPaid / txnCount /
    // recent list (money is money), just not towards coverage.  Refunds
    // are excluded from coverage entirely (they don't buy dues).
    auto rows = db_->query(
        "WITH win AS ("
        "  SELECT ("
        "    CASE"
        "      WHEN date_part('day', now()) <= 14"
        "        THEN date_trunc('month', now() AT TIME ZONE 'UTC') - interval '1 month'"
        "      ELSE date_trunc('month', now() AT TIME ZONE 'UTC')"
        "    END + interval '14 days'"
        "  ) AS cur_start"
        "),"
        // Only this program's open registrations are rendered (the final
        // join), so every payments roll-up below is limited to them, and
        // the monthly dues rate is read once (11/16 #tuition load: the
        // roll-ups covered the whole club, fh_monthly_dues_usd ran twice
        // per payment cycle — ~3,700 calls a tab).
        "regs AS MATERIALIZED ("
        "  SELECT DISTINCT la_registration_id FROM person_la_memberships"
        "   WHERE la_program_id = $1::bigint AND ended_at IS NULL AND la_registration_id IS NOT NULL"
        "),"
        "dues_rate AS MATERIALIZED (SELECT fh_monthly_dues_usd($2::int) AS usd),"
        "win2 AS ("
        "  SELECT cur_start,"
        "         cur_start + interval '1 month' AS cur_end,"
        "         cur_start - interval '1 month' AS prev_start"
        "    FROM win"
        "),"
        // Next upcoming 1st-Friday due date (today's if not yet passed,
        // else next month's) — the "final notice" flag below compares
        // each member's next_due_at against this rollover.
        "due_cycle AS ("
        "  SELECT CASE"
        "           WHEN (now() AT TIME ZONE 'UTC')::date <= first_friday_of_month(now())"
        "             THEN first_friday_of_month(now())"
        "           ELSE first_friday_of_month(now() + interval '1 month')"
        "         END AS upcoming_due"
        "),"
        "person_own_email AS ("
        // Prefer is_primary=true, then most-recently-created. One row per person.
        "  SELECT DISTINCT ON (pe.person_id) pe.person_id, pe.email"
        "    FROM person_emails pe"
        "   ORDER BY pe.person_id, pe.is_primary DESC NULLS LAST, pe.created_at DESC NULLS LAST, pe.id DESC"
        "),"
        "parent_email AS ("
        // Youth players (parent_person_id set) — parent's best email, same
        // is_primary-preferred / most-recent tiebreak as person_own_email.
        "  SELECT DISTINCT ON (p.id) p.id AS person_id, pe.email"
        "    FROM persons p"
        "    JOIN person_emails pe ON pe.person_id = p.parent_person_id"
        "   WHERE p.parent_person_id IS NOT NULL"
        "   ORDER BY p.id, pe.is_primary DESC NULLS LAST, pe.created_at DESC NULLS LAST, pe.id DESC"
        "),"
        "primary_email AS ("
        // Person's own email wins when present; youth with no email of
        // their own fall back to the parent's best email.
        "  SELECT p.id AS person_id,"
        "         COALESCE(NULLIF(poe.email, ''), pare.email) AS email"
        "    FROM persons p"
        "    LEFT JOIN person_own_email poe ON poe.person_id = p.id"
        "    LEFT JOIN parent_email     pare ON pare.person_id = p.id"
        "),"
        "person_own_phone AS ("
        "  SELECT DISTINCT ON (pp2.person_id)"
        "         pp2.person_id, pp2.phone_number, pp2.can_receive_sms, pp2.can_receive_calls"
        "    FROM person_phones pp2"
        "   ORDER BY pp2.person_id, pp2.is_primary DESC NULLS LAST, pp2.created_at DESC NULLS LAST, pp2.id DESC"
        "),"
        "parent_phone AS ("
        // Youth players — parent's best phone, same tiebreak as person_own_phone.
        "  SELECT DISTINCT ON (p.id)"
        "         p.id AS person_id, pp2.phone_number, pp2.can_receive_sms, pp2.can_receive_calls"
        "    FROM persons p"
        "    JOIN person_phones pp2 ON pp2.person_id = p.parent_person_id"
        "   WHERE p.parent_person_id IS NOT NULL"
        "   ORDER BY p.id, pp2.is_primary DESC NULLS LAST, pp2.created_at DESC NULLS LAST, pp2.id DESC"
        "),"
        "primary_phone AS ("
        // Person's own phone wins when present; youth with no phone of
        // their own fall back to the parent's best phone.
        "  SELECT p.id AS person_id,"
        "         COALESCE(NULLIF(pop.phone_number, ''), parp.phone_number) AS phone_number,"
        "         COALESCE(pop.can_receive_sms,   parp.can_receive_sms)   AS can_receive_sms,"
        "         COALESCE(pop.can_receive_calls, parp.can_receive_calls) AS can_receive_calls"
        "    FROM persons p"
        "    LEFT JOIN person_own_phone pop ON pop.person_id = p.id"
        "    LEFT JOIN parent_phone     parp ON parp.person_id = p.id"
        "),"
        // All payment CTEs key on `la_registration_id` and DO NOT filter
        // by `pp.la_program_id`.  Rationale: LA sometimes tags a
        // transaction with the programId of the invoice's originating
        // cycle rather than the current cycle's programId (e.g. a Mens
        // regId currently under program 5039300 may have transactions
        // stamped with the previous cycle's 5005948).  Because a
        // `la_registration_id` is unique across all LA programs, joining
        // solely on registrationId is safe and captures ALL payments
        // that LA itself attributes to this registration (matching LA's
        // authoritative `amountPaid` field).  Rows without a
        // registrationId (rare — legacy payments prior to that field
        // being captured) are excluded from coverage math and aggregates
        // for this membership-oriented view.
        "agg AS ("
        "  SELECT pp.la_registration_id,"
        "         SUM(CASE WHEN pp.txn_type NOT IN ('Refund','Partial Refund') THEN pp.amount ELSE 0 END) AS total_paid,"
        "         SUM(CASE WHEN pp.txn_type IN ('Refund','Partial Refund')     THEN pp.amount ELSE 0 END) AS total_refunded,"
        "         COUNT(*) FILTER (WHERE pp.txn_type NOT IN ('Refund','Partial Refund')) AS txn_count,"
        "         MIN(pp.paid_at) FILTER (WHERE pp.txn_type NOT IN ('Refund','Partial Refund')) AS first_paid_at,"
        "         MAX(pp.paid_at) FILTER (WHERE pp.txn_type NOT IN ('Refund','Partial Refund')) AS last_paid_at"
        "    FROM person_payments pp"
        "   WHERE pp.la_registration_id IN (SELECT la_registration_id FROM regs)"
        "   GROUP BY pp.la_registration_id"
        "),"
        // Per-cycle coverage window.  Payments are summed by
        // (la_registration_id, pay_cycle_start) BEFORE we compute how
        // many cycles they cover — the $1 reg fee + $34 prorate paid
        // in the same cycle sum to $35 and cover 1 cycle (2026-07-13
        // per owner directive; the previous per-transaction check
        // required a single ≥ $35 payment and dropped valid prorate
        // signups to 'overdue').  For a cycle-sum of $A, the window
        // covers cycles [C, C + N-1] where N = ROUND($A / monthly dues),
        // min 1 — rate from dues_policies via fh_monthly_dues_usd($2).
        // Threshold 80% of a month excludes lone $1 reg fees while
        // accepting the shortest realistic prorate (Feb 28-day cycles).
        //   pay_cycle_start = 15th-of-month for the cycle the payment
        //                     falls in.  Derived as:
        //                       date_trunc('month', paid_at - 14d) + 14d
        //                     (paid Apr 20 → Apr 15; paid Apr 5 → Mar 15).
        //   pay_cycle_end   = pay_cycle_start + N months  (exclusive).
        "payment_coverage AS ("
        "  SELECT la_registration_id, pay_cycle_start,"
        "         pay_cycle_start"
        "           + (GREATEST(1, ROUND(cycle_paid / (SELECT usd FROM dues_rate))::int) * interval '1 month') AS pay_cycle_end"
        "    FROM ("
        "      SELECT pp.la_registration_id,"
        "             (date_trunc('month', pp.paid_at - interval '14 days') + interval '14 days') AS pay_cycle_start,"
        "             SUM(pp.amount) AS cycle_paid"
        "        FROM person_payments pp"
        "       WHERE pp.la_registration_id IN (SELECT la_registration_id FROM regs)"
        "         AND pp.txn_type NOT IN ('Refund','Partial Refund')"
        "       GROUP BY pp.la_registration_id,"
        "                (date_trunc('month', pp.paid_at - interval '14 days') + interval '14 days')"
        "    ) per_cycle"
        "   WHERE cycle_paid >= 0.8 * (SELECT usd FROM dues_rate)"
        "),"
        "covers_current AS ("
        "  SELECT DISTINCT pc.la_registration_id"
        "    FROM payment_coverage pc CROSS JOIN win2 w"
        "   WHERE pc.pay_cycle_start <= w.cur_start"
        "     AND pc.pay_cycle_end   >  w.cur_start"
        "),"
        "covers_previous AS ("
        "  SELECT DISTINCT pc.la_registration_id"
        "    FROM payment_coverage pc CROSS JOIN win2 w"
        "   WHERE pc.pay_cycle_start <= w.prev_start"
        "     AND pc.pay_cycle_end   >  w.prev_start"
        "),"
        // End of the last covered cycle per registration.  Used to
        // compute `days_overdue`: for an 'overdue' member (nothing
        // covers the previous or current cycle) the clock starts the
        // moment their last paid-for coverage window ended.  For a
        // 'never'-paid member there is no coverage row, so the SELECT
        // falls back to la_registered_at instead.
        "last_covered_end AS ("
        "  SELECT la_registration_id, MAX(pay_cycle_end) AS end_ts"
        "    FROM payment_coverage"
        "   GROUP BY la_registration_id"
        "),"
        "last_amt AS ("
        "  SELECT DISTINCT ON (pp.la_registration_id)"
        "         pp.la_registration_id, pp.amount AS last_amount"
        "    FROM person_payments pp"
        "   WHERE pp.la_registration_id IN (SELECT la_registration_id FROM regs)"
        "     AND pp.txn_type NOT IN ('Refund','Partial Refund')"
        "   ORDER BY pp.la_registration_id, pp.paid_at DESC"
        "),"
        "recent AS ("
        // Extend the recent-txns window to the start of the previous
        // billing cycle (prev_start) so the frontend has both current
        // + previous cycles available for its own filtering.
        "  SELECT pp.la_registration_id,"
        "         jsonb_agg(jsonb_build_object("
        "             'transactionId', pp.la_transaction_id,"
        "             'amount',        pp.amount,"
        "             'txnType',       pp.txn_type,"
        "             'paidAt',        TO_CHAR(pp.paid_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),"
        "             'gateway',       pp.gateway"
        "         ) ORDER BY pp.paid_at DESC) AS txns"
        "    FROM person_payments pp, win2"
        "   WHERE pp.la_registration_id IN (SELECT la_registration_id FROM regs)"
        //  Wide enough for both the dues cycle (prev_start) and the
        //  calendar-month "This Month" total on #payments, which needs
        //  the whole current month even on the 15th+ when prev_start
        //  has already rolled past the 1st.
        "     AND pp.paid_at >= LEAST(win2.prev_start,"
        "                             date_trunc('month', now()) - interval '1 month')"
        "   GROUP BY pp.la_registration_id"
        "),"
        // #payments month pills (owner 2026-11-11: "i want to see previous
        // months"): every payment since the current budget year began
        // (budget_years.starts_on, Aug 1), never less than the recent
        // window above.
        "year_txns AS ("
        "  SELECT pp.la_registration_id,"
        "         jsonb_agg(jsonb_build_object("
        "             'transactionId', pp.la_transaction_id,"
        "             'amount',        pp.amount,"
        "             'txnType',       pp.txn_type,"
        "             'paidAt',        TO_CHAR(pp.paid_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),"
        "             'gateway',       pp.gateway,"
        "             'cleared',       (pp.txn_type <> 'Bank' OR pp.raw ? 'bankTransferId')"
        "         ) ORDER BY pp.paid_at DESC) AS txns"
        "    FROM person_payments pp"
        "   WHERE pp.la_registration_id IN (SELECT la_registration_id FROM regs)"
        "     AND pp.paid_at >= LEAST(date_trunc('month', now()) - interval '1 month',"
        "             COALESCE((SELECT byr.starts_on FROM budget_years byr"
        "                        WHERE byr.starts_on <= CURRENT_DATE AND byr.ends_on >= CURRENT_DATE"
        "                        ORDER BY byr.starts_on DESC LIMIT 1)::timestamptz,"
        "                      date_trunc('month', now()) - interval '1 month'))"
        "   GROUP BY pp.la_registration_id"
        ")"
        "SELECT p.id AS person_id, p.first_name, p.last_name,"
        "       TO_CHAR(p.birth_date, 'YYYY-MM-DD') AS dob,"
        "       pe.email                  AS email,"
        "       ph.phone_number           AS phone,"
        "       COALESCE(ph.can_receive_sms,   FALSE) AS phone_sms,"
        "       COALESCE(ph.can_receive_calls, FALSE) AS phone_call,"
        "       p.la_user_id::bigint AS la_user_id,"
        "       m.la_registration_id      AS la_registration_id,"
        "       TO_CHAR(m.la_registered_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS la_registered_iso,"
        // Normalized due-date anchor (migration 117).  Read directly
        // from the membership row so the operator dropdown override
        // takes effect immediately without waiting for the CTE math
        // above to rewrite itself.
        "       TO_CHAR(m.next_due_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS next_due_iso,"
        "       m.next_due_source          AS next_due_source,"
        // LA-authoritative bucket, snapshotted by LaProgramSync on each
        // sync from outstandingBalance (migration 270) — same source for
        // active AND inactive-tier members, unlike status/days_overdue
        // above which are locally-derived.
        // less any Bank payment LA has not applied yet (mig 690)
        "       fh_membership_months_overdue(m.id) AS months_overdue,"
        "       COALESCE(agg.total_paid,     0) AS total_paid,"        "       COALESCE(agg.total_refunded, 0) AS total_refunded,"
        "       COALESCE(agg.txn_count,      0) AS txn_count,"
        "       TO_CHAR(agg.first_paid_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS first_paid_iso,"
        "       TO_CHAR(agg.last_paid_at  AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS last_paid_iso,"
        "       COALESCE(la.last_amount, 0) AS last_amount,"
        "       COALESCE(recent.txns, '[]'::jsonb) AS recent_txns,"
        "       COALESCE(yt.txns, '[]'::jsonb) AS year_txns,"
        // Status: when next_due_at is populated (post-migration 117),
        // it's the authoritative anchor and beats the derived cycle
        // math — so operator dropdown overrides take effect the next
        // page load.  Falls back to the coverage CTEs for the small
        // set of rows where next_due_at is somehow still NULL.
        "       CASE"
        "         WHEN m.next_due_at IS NOT NULL AND m.next_due_at > now()"
        "                                                   THEN 'current'"
        "         WHEN m.next_due_at IS NOT NULL            THEN 'overdue'"
        "         WHEN agg.last_paid_at IS NULL             THEN 'never'"
        "         WHEN cc.la_registration_id IS NOT NULL    THEN 'current'"
        "         WHEN cp.la_registration_id IS NOT NULL    THEN 'behind'"
        "         ELSE 'overdue'"
        "       END AS status,"
        // days_overdue: whole calendar days between "when the money
        // was due" and today (UTC).  Sources of the due date:
        //   • 'never'   → la_registered_at (their signup starts the
        //                 clock; a brand-new prorate signup is
        //                 therefore N days overdue where N = today −
        //                 reg_date)
        //   • 'overdue' → end of the last cycle they had coverage for
        //                 (i.e. the first uncovered moment); e.g. if
        //                 their last payment covered through the May
        //                 cycle (ends May 15 exclusive), on July 15
        //                 they are 61 days overdue.
        //   • 'behind'  → 0 (they're within the grace of the current
        //                 cycle after covering the previous cycle).
        //   • 'current' → 0.
        // Wrapped in GREATEST(0, …) so we never surface a negative
        // count if la_registered_at is in the future for any reason.
        //
        // As with `status` above, next_due_at wins when set — the
        // dropdown override then propagates to the badge on next
        // page load.
        "       CASE"
        "         WHEN m.next_due_at IS NOT NULL AND m.next_due_at > now()"
        "           THEN 0"
        "         WHEN m.next_due_at IS NOT NULL"
        "           THEN GREATEST(0, ((now() AT TIME ZONE 'UTC')::date"
        "                             - (m.next_due_at AT TIME ZONE 'UTC')::date))"
        "         WHEN agg.last_paid_at IS NULL AND m.la_registered_at IS NULL"
        "           THEN 0"
        "         WHEN agg.last_paid_at IS NULL"
        "           THEN GREATEST(0, ((now() AT TIME ZONE 'UTC')::date"
        "                             - (m.la_registered_at AT TIME ZONE 'UTC')::date))"
        "         WHEN cc.la_registration_id IS NOT NULL THEN 0"
        "         WHEN cp.la_registration_id IS NOT NULL THEN 0"
        "         WHEN lce.end_ts IS NOT NULL"
        "           THEN GREATEST(0, ((now() AT TIME ZONE 'UTC')::date"
        "                             - (lce.end_ts AT TIME ZONE 'UTC')::date))"
        "         ELSE 0"
        "       END AS days_overdue,"
        // final_notice: true when next_due_at's month already falls a
        // full calendar month (or more) before the upcoming rollover —
        // i.e. if still unpaid at that rollover, this person will be
        // carrying TWO unpaid cycles (owner protocol 2026-08-05). Both
        // dates are always month-aligned (first-Friday anchors), so a
        // plain month_trunc comparison is exact — no day-count fudging.
        "       (m.next_due_at IS NOT NULL"
        "        AND date_trunc('month', dc.upcoming_due::timestamptz)"
        "            > date_trunc('month', m.next_due_at)) AS final_notice,"
        // 🎓 scholarship (mig 1990): a free LA registration (NA_FREE, $0
        // billed) for someone who isn't a volunteer / injured — plays
        // free, never counted as a paid member.
        "       COALESCE(fh_dues_free_reason(m.person_id),"
        "                CASE WHEN m.la_payment_status = 'NA_FREE' THEN 'scholarship' END) AS free_reason,"
        "       TO_CHAR(dc.upcoming_due, 'YYYY-MM-DD') AS upcoming_due_iso"
        "  FROM person_la_memberships m"
        "  CROSS JOIN due_cycle dc"
        "  JOIN persons p ON p.id = m.person_id"
        "  LEFT JOIN primary_email pe   ON pe.person_id          = p.id"
        "  LEFT JOIN primary_phone ph   ON ph.person_id          = p.id"
        "  LEFT JOIN agg                ON agg.la_registration_id    = m.la_registration_id"
        "  LEFT JOIN last_amt la        ON la.la_registration_id     = m.la_registration_id"
        "  LEFT JOIN recent             ON recent.la_registration_id = m.la_registration_id"
        "  LEFT JOIN year_txns yt       ON yt.la_registration_id = m.la_registration_id"
        "  LEFT JOIN covers_current  cc ON cc.la_registration_id     = m.la_registration_id"
        "  LEFT JOIN covers_previous cp ON cp.la_registration_id     = m.la_registration_id"
        "  LEFT JOIN last_covered_end lce ON lce.la_registration_id  = m.la_registration_id"
        " WHERE m.la_program_id = $1::bigint AND m.ended_at IS NULL"
        " ORDER BY"
        // Sort matches the same next_due_at-first logic used by
        // `status` above so operator-overridden rows land in the
        // right group.
        "   CASE"
        "     WHEN m.next_due_at IS NOT NULL AND m.next_due_at > now() THEN 3"  // current
        "     WHEN m.next_due_at IS NOT NULL                            THEN 1"  // overdue
        "     WHEN agg.last_paid_at IS NULL             THEN 0"
        "     WHEN cc.la_registration_id IS NOT NULL    THEN 3"   // current
        "     WHEN cp.la_registration_id IS NOT NULL    THEN 2"   // behind
        "     ELSE 1"                                             // overdue
        "   END,"
        "   agg.last_paid_at ASC NULLS FIRST,"
        "   p.last_name, p.first_name",
        {std::to_string(programId), std::to_string(WelcomeLog::kLighthouseClubId)}
    );

    out.reserve(rows.size());
    for (const auto& r : rows) {
        MemberRow m;
        if (!r["person_id"].is_null()) m.personId = r["person_id"].as<int>();
        if (!r["la_user_id"].is_null()) m.laUserId = r["la_user_id"].as<long long>();
        if (!r["la_registration_id"].is_null())
            m.laRegistrationId = r["la_registration_id"].as<long long>();
        if (!r["first_name"].is_null()) m.firstName = r["first_name"].c_str();
        if (!r["last_name"].is_null())  m.lastName  = r["last_name"].c_str();
        if (!r["dob"].is_null())        m.dob       = r["dob"].c_str();
        if (!r["email"].is_null())      m.email     = r["email"].c_str();
        if (!r["phone"].is_null())      m.phone     = r["phone"].c_str();
        if (!r["phone_sms"].is_null())  m.phoneSms  = r["phone_sms"].as<bool>();
        if (!r["phone_call"].is_null()) m.phoneCall = r["phone_call"].as<bool>();
        if (!r["la_registered_iso"].is_null())
            m.laRegisteredAt = r["la_registered_iso"].c_str();
        if (!r["next_due_iso"].is_null())
            m.nextDueAt = r["next_due_iso"].c_str();
        if (!r["next_due_source"].is_null())
            m.nextDueSource = r["next_due_source"].c_str();
        if (!r["months_overdue"].is_null())
            m.monthsOverdue = r["months_overdue"].as<int>();
        if (!r["status"].is_null())     m.status    = r["status"].c_str();
        if (!r["total_paid"].is_null())      m.totalPaid     = r["total_paid"].as<double>();
        if (!r["total_refunded"].is_null())  m.totalRefunded = r["total_refunded"].as<double>();
        if (!r["txn_count"].is_null())       m.txnCount      = r["txn_count"].as<int>();
        if (!r["first_paid_iso"].is_null())  m.firstPaidAt   = r["first_paid_iso"].c_str();
        if (!r["last_paid_iso"].is_null())   m.lastPaidAt    = r["last_paid_iso"].c_str();
        if (!r["last_amount"].is_null())     m.lastAmount    = r["last_amount"].as<double>();
        if (!r["days_overdue"].is_null())    m.daysOverdue   = r["days_overdue"].as<int>();
        if (!r["final_notice"].is_null())    m.finalNotice   = r["final_notice"].as<bool>();
        if (!r["upcoming_due_iso"].is_null()) m.upcomingDueAt = r["upcoming_due_iso"].c_str();
        // Volunteers (club_volunteers, mig 704) and the injured (mig 715)
        // owe no dues: their own status, never a final notice, whatever
        // LA's ledger says.
        if (!r["free_reason"].is_null()) {
            m.status      = r["free_reason"].c_str();
            m.finalNotice = false;
        }

        // recent_txns (card + billing badge) and year_txns (month pills)
        // share one shape.
        auto parseTxns = [](const pqxx::field& f, std::vector<RecentTxn>& into) {
            if (f.is_null()) return;
            try {
                auto arr = json::parse(f.c_str());
                if (!arr.is_array()) return;
                for (const auto& t : arr) {
                    RecentTxn rt;
                    if (t.contains("transactionId") && t["transactionId"].is_number())
                        rt.transactionId = t["transactionId"].get<long long>();
                    if (t.contains("amount") && t["amount"].is_number())
                        rt.amount = t["amount"].get<double>();
                    if (t.contains("txnType") && t["txnType"].is_string())
                        rt.txnType = t["txnType"].get<std::string>();
                    if (t.contains("paidAt") && t["paidAt"].is_string())
                        rt.paidAt = t["paidAt"].get<std::string>();
                    if (t.contains("gateway") && t["gateway"].is_string())
                        rt.gateway = t["gateway"].get<std::string>();
                    if (t.contains("cleared") && t["cleared"].is_boolean())
                        rt.cleared = t["cleared"].get<bool>();
                    into.push_back(std::move(rt));
                }
            } catch (const std::exception& e) {
                std::cerr << "[PersonPayments::loadMembersForProgram] txns parse failed: "
                          << e.what() << std::endl;
            }
        };
        parseTxns(r["recent_txns"], m.recentTxns);
        parseTxns(r["year_txns"],   m.yearTxns);
        out.push_back(std::move(m));
    }
    return out;
}

std::string PersonPayments::programName(long long programId) {
    if (!db_ || programId <= 0) return "";
    auto res = db_->query(
        "SELECT program_name FROM leagueapps_programs WHERE program_id = $1::bigint",
        {std::to_string(programId)});
    if (res.empty() || res[0]["program_name"].is_null()) return "";
    return res[0]["program_name"].c_str();
}

// ────────────────────────────────────────────────────────────────────────
// Operator override: set next_due_at on the currently-open
// person_la_memberships row for a given la_registration_id.  Called by
// PaymentsController when the operator picks a Friday from the dropdown
// on the payments card.
//
// Semantics:
//   • Writes `next_due_at`, marks `next_due_source='operator_override'`,
//     touches `next_due_updated_at`, and stores an optional note.
//   • ONLY updates the open (ended_at IS NULL) row for the reg — closed
//     rows are historical and should stay put.
//   • `iso` is parsed by Postgres (accepts 'YYYY-MM-DD',
//     'YYYY-MM-DDTHH:MM:SSZ', etc.).
// ────────────────────────────────────────────────────────────────────────
bool PersonPayments::setOperatorNextDueByRegistration(long long laRegistrationId,
                                                      const std::string& iso,
                                                      const std::string& note) {
    if (laRegistrationId <= 0 || iso.empty()) return false;
    if (!db_) return false;

    // Note is optional — pass NULL when empty so we don't overwrite
    // any prior explanatory text with a blank on a bare-friday update.
    const char* sql =
        "UPDATE person_la_memberships"
        "   SET next_due_at         = $2::timestamptz,"
        "       next_due_source     = 'operator_override',"
        "       next_due_updated_at = now(),"
        "       next_due_note       = COALESCE(NULLIF($3::text, ''), next_due_note)"
        " WHERE la_registration_id = $1::bigint"
        "   AND ended_at IS NULL";
    auto res = db_->query(
        sql,
        {std::to_string(laRegistrationId), iso, note}
    );
    return res.affected_rows() > 0;
}