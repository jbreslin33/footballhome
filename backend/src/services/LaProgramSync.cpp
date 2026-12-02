#include "LaProgramSync.h"

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <sstream>
#include <vector>

#include "../database/Database.h"
#include "../models/PersonLinker.h"
#include "../models/PersonPayments.h"
#include "../models/DuesPolicy.h"
#include "LeagueAppsService.h"

namespace {

// Uppercase ASCII copy used to match LA registrationStatus.
std::string upperAscii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return out;
}

// LA records use either `userId` (number/string) or, on older feeds,
// `memberId`.  Always normalise to a string so it can key external_person_
// aliases.external_user_id (TEXT).  Returns empty string when neither
// field is present.
std::string extractUserId(const nlohmann::json& rec) {
    auto take = [&](const char* key) -> std::string {
        auto it = rec.find(key);
        if (it == rec.end() || it->is_null()) return {};
        if (it->is_string())               return it->get<std::string>();
        if (it->is_number_integer())       return std::to_string(it->get<long long>());
        if (it->is_number_unsigned())      return std::to_string(it->get<unsigned long long>());
        if (it->is_number_float())         return std::to_string(static_cast<long long>(it->get<double>()));
        return {};
    };
    std::string uid = take("userId");
    if (uid.empty()) uid = take("memberId");
    return uid;
}

// Extract the LA `registrationId` from a registration record as an int64.
// Returns 0 when absent (which recordMembership() treats as "don't know").
long long extractRegistrationId(const nlohmann::json& rec) {
    auto it = rec.find("registrationId");
    if (it == rec.end() || it->is_null()) return 0;
    if (it->is_number_integer())  return it->get<long long>();
    if (it->is_number_unsigned()) return static_cast<long long>(it->get<unsigned long long>());
    if (it->is_number_float())    return static_cast<long long>(it->get<double>());
    if (it->is_string()) {
        try { return std::stoll(it->get<std::string>()); }
        catch (...) { return 0; }
    }
    return 0;
}

// Extract a plausible "registered at" ISO timestamp (UTC) from a raw LA
// registration record.  LA payloads have carried the field under several
// names depending on program vintage / API version; try the common
// suspects in a defined priority order and normalise to ISO.
//
// Keep this as the single source for deriving registration time from LA.
// Returns "" when nothing matches (recordMembership then leaves
// la_registered_at NULL, and projected-prorate silently shows $0 as before).
std::string extractRegisteredIso(const nlohmann::json& rec) {
    static const char* kCandidates[] = {
        "registrationDate",
        "registrationCreatedAt",
        "dateRegistered",
        "signupDate",
        "createdOn",
        "dateCreated",
        "created",
        "lastUpdated",
    };

    for (const char* key : kCandidates) {
        auto it = rec.find(key);
        if (it == rec.end() || it->is_null()) continue;

        if (it->is_number()) {
            const double v = it->get<double>();
            if (v < 1'000'000'000'000.0) continue;   // implausibly small for millis
            const long long millis = static_cast<long long>(v);
            const std::time_t secs = static_cast<std::time_t>(millis / 1000);
            struct tm buf;
            gmtime_r(&secs, &buf);
            char out[32];
            std::snprintf(out, sizeof(out),
                          "%04d-%02d-%02dT%02d:%02d:%02dZ",
                          buf.tm_year + 1900, buf.tm_mon + 1, buf.tm_mday,
                          buf.tm_hour, buf.tm_min, buf.tm_sec);
            return out;
        }
        if (it->is_string()) {
            const std::string s = it->get<std::string>();
            if (s.size() < 10) continue;
            return s;   // Postgres TIMESTAMPTZ is forgiving with ISO strings.
        }
    }
    return {};
}

} // namespace

LaProgramSync::Result LaProgramSync::run(int programId) {
    Result out;

    const auto t0 = std::chrono::steady_clock::now();
    auto recs = LeagueAppsService::getInstance().fetchProgramRegistrations(programId);
    const auto tFetch = std::chrono::steady_clock::now();

    PersonLinker linker;

    // Deferred payment/next-due snapshot writes — collected during the
    // per-record loop, then flushed as one multi-VALUES UPDATE below.
    // Collapses one round-trip-per-rec into one round-trip-per-program,
    // cutting ~30ms × N per sync for large programs (pickup: 80 recs).
    //
    // We inline values via Database::escape() (which uses
    // pqxx::connection::quote — safely quotes text, integers go through
    // to_string) rather than pqxx exec_params, which is capped at 16
    // parameters by our Database::query wrapper (libpqxx 6 variadic).
    struct PendingSnap {
        long long regId;
        long long ownedCents;
        long long paidCents;
        std::string paymentStatus;
        int monthsOverdue;
    };
    std::vector<PendingSnap> pendingSnaps;
    pendingSnaps.reserve(recs.size());

    // Steady state (owner 11/16 #tuition load): ONE query finds the records
    // whose per-record linkLa + recordMembership writes would change
    // nothing; they skip those ~6-12 round trips each.  Opening #tuition
    // syncs 10 programs at once on an 8-connection pool, so ~600 tiny
    // queries per program queued behind each other (db 200 ms alone →
    // ~2 s in the burst).  New / changed records still take the full path.
    std::unordered_map<std::size_t, int> unchanged;
    {
        std::vector<PersonLinker::SyncProbe> probes;
        probes.reserve(recs.size());
        for (const auto& rec : recs) {
            PersonLinker::SyncProbe p;
            p.rec = &rec;
            std::string st;
            if (auto it = rec.find("registrationStatus"); it != rec.end() && it->is_string()) st = upperAscii(it->get<std::string>());
            p.member = st == "SPOT_RESERVED" || st == "SPOT_PENDING" || st == "WAITING_LIST";
            p.registrationId = extractRegistrationId(rec);
            if (p.member) p.registeredAtIso = extractRegisteredIso(rec);
            probes.push_back(std::move(p));
        }
        unchanged = linker.unchangedRecords(probes, programId);
    }

    std::size_t recIdx = 0;
    for (auto& rec : recs) {
        const std::size_t thisIdx = recIdx++;
        std::string statusRaw;
        if (auto it = rec.find("registrationStatus"); it != rec.end() && it->is_string()) {
            statusRaw = it->get<std::string>();
        }
        const std::string status = upperAscii(statusRaw);

        const std::string uid = extractUserId(rec);
        if (uid.empty()) {
            out.recs.push_back(std::move(rec));
            continue;
        }

        out.statusByUser[uid] = status;

        // Capture LA's authoritative per-registration payment state so
        // the payments screen can reconcile against it on every load.
        const long long regId = extractRegistrationId(rec);
        if (regId > 0) {
            auto readNum = [&](const char* key) -> double {
                auto it = rec.find(key);
                if (it == rec.end() || it->is_null()) return 0.0;
                if (it->is_number()) return it->get<double>();
                if (it->is_string()) {
                    try { return std::stod(it->get<std::string>()); }
                    catch (...) { return 0.0; }
                }
                return 0.0;
            };
            LaPayment lp;
            lp.amountPaid  = readNum("amountPaid");
            lp.totalDue    = readNum("totalAmountDue");
            lp.outstanding = readNum("outstandingBalance");
            if (auto it = rec.find("paymentStatus"); it != rec.end() && it->is_string()) {
                lp.paymentStatus = upperAscii(it->get<std::string>());
            }
            out.paymentByRegistration[regId] = lp;
        }

        // Membership gate (user directive 2026-07-12): a person is a
        // member of this LA program ONLY if their registrationStatus is
        // one of the three statuses the LA console displays by default —
        //   SPOT_RESERVED, SPOT_PENDING, WAITING_LIST.
        // Every other status (DROPPED, CANCELED, DECLINED, REFUNDED, …)
        // is treated as "not currently a member of this program".  The
        // person is still linked via linkLa (so their alias/contact info
        // stays fresh), but no membership row is opened, and the
        // end-of-loop closeStaleMemberships sweep will END any pre-existing
        // open row for this program.  This replaces the earlier "presence
        // == member" heuristic which caused dropped-out folks to keep
        // showing up under the Members board (see 2026-07-03 comment
        // below — superseded).
        const bool isMember =
               status == "SPOT_RESERVED"
            || status == "SPOT_PENDING"
            || status == "WAITING_LIST";

        if (isMember) {
            out.activeUserIds.insert(uid);
        }

        // Link EVERY reg (member or not) so aliases + contact info stay
        // current for people who later re-join.  Only WRITE the
        // membership row when isMember == true.
        try {
            // Steady records: the alias already resolves (the person id
            // came back with the check) and nothing would be written.
            const auto un = unchanged.find(thisIdx);
            const bool steady = un != unchanged.end();
            PersonLinker::Result r;
            if (steady) r.personId = un->second;
            else        r = linker.linkLa(rec);
            if (!r.skipReason.empty()) {
                std::cerr << "[la-sync program=" << programId
                          << "] linkLa skipped userId=" << uid
                          << ": " << r.skipReason << std::endl;
                // 🔗 A member we can't link goes on the to-do list (mig 5297;
                // Veysel Tut sat unlinked 11/28–12/02 with only this log line).
                if (isMember) {
                    try {
                        auto str = [&](const char* k) {
                            return (rec.contains(k) && rec[k].is_string()) ? rec[k].get<std::string>() : std::string{};
                        };
                        std::string name = str("firstName");
                        const std::string last = str("lastName");
                        if (!last.empty()) name += (name.empty() ? "" : " ") + last;
                        Database::getInstance()->query(
                            "SELECT fh_la_sync_skip($1, $2::bigint, $3, $4::int, $5)",
                            {uid, std::to_string(programId), r.skipReason,
                             std::to_string(r.conflictPersonId), name});
                    } catch (const std::exception& e) {
                        std::cerr << "[la-sync program=" << programId
                                  << "] skip to-do failed userId=" << uid << ": " << e.what() << std::endl;
                    }
                }
            } else if (r.personId > 0) {
                out.personIdByUserId[uid] = r.personId;
            }
            if (r.skipReason.empty() && r.personId > 0 && isMember) {
                // Pull LA's authoritative registration timestamp so
                // recordMembership can populate person_la_memberships
                // .la_registered_at on INSERT (and backfill if NULL on
                // update).  Without this, mid-cycle signups land with a
                // NULL reg-date and billing-badge.projectedProrate
                // returns $0 (tooltip: "no LA registration date on
                // record").  See PersonLinker.h recordMembership doc
                // + billing-badge.js.
                const std::string regIso = extractRegisteredIso(rec);
                if (!steady) linker.recordMembership(r.personId, programId, regId, regIso);

                // Snapshot LA-authoritative billing state onto the
                // membership row (migration 117) — payments card reads
                // these directly rather than re-fetching LA per render.
                //
                // Also SEED `next_due_at` on rows that don't have one
                // yet: 1st Friday of the month AFTER their la_registered_at.
                // Operator overrides (`next_due_source='operator_override'`)
                // and payment-advance moves are never touched here — the
                // CASE clauses below only rewrite when the value is NULL.
                if (regId > 0) {
                    // Defer to the batched flush below; keep the value
                    // pipeline (LaPayment → cents → status) identical to
                    // the historical per-record path so semantics don't
                    // drift.
                    const LaPayment& lpSnap = out.paymentByRegistration[regId];
                    PendingSnap snap;
                    snap.regId         = regId;
                    snap.ownedCents    = static_cast<long long>(
                        std::llround(lpSnap.totalDue   * 100.0));
                    snap.paidCents     = static_cast<long long>(
                        std::llround(lpSnap.amountPaid * 100.0));
                    snap.paymentStatus = lpSnap.paymentStatus;
                    // Bucket by LA's authoritative outstandingBalance, not
                    // a locally-derived amount, so active AND inactive-tier
                    // members get the same treatment (owner directive
                    // 2026-08-08). min 0 — a $0 or negative (credit)
                    // balance is not "overdue".  FULL months since
                    // migration 416 (floor, not ceil): $36 is 1 month, and
                    // the eligibility line is pause_after_months full months.
                    snap.monthsOverdue = lpSnap.outstanding > 0.0
                        ? static_cast<int>(std::floor(lpSnap.outstanding / DuesPolicy::current().monthlyDuesUsd))
                        : 0;
                    pendingSnaps.push_back(std::move(snap));
                }
            }
        } catch (const std::exception& e) {
            std::cerr << "[la-sync program=" << programId
                      << "] linkLa failed userId=" << uid
                      << ": " << e.what() << std::endl;
        }

        out.recs.push_back(std::move(rec));
    }

    // Flush deferred snapshots as ONE multi-VALUES UPDATE.  Values are
    // escaped via Database::escape() (backed by pqxx::connection::quote)
    // to sidestep the 16-parameter cap in Database::query and to keep
    // the payload SQL-injection-safe.  Semantics are byte-identical to
    // the per-record UPDATE that used to run inside the loop: the
    // CASE clauses reference plm.* so operator overrides + payment
    // advances remain untouched, and (la_registration_id, ended_at IS
    // NULL) still matches exactly one row per snapshot.
    if (!pendingSnaps.empty()) {
        try {
            auto* db = Database::getInstance();
            std::ostringstream valuesSql;
            for (std::size_t i = 0; i < pendingSnaps.size(); ++i) {
                const auto& s = pendingSnaps[i];
                if (i) valuesSql << ",";
                valuesSql << "("  << s.regId       << "::bigint,"
                                  << s.ownedCents  << "::int,"
                                  << s.paidCents   << "::int,"
                          << db->escape(s.paymentStatus) << "::text,"
                                  << s.monthsOverdue << "::int)";
            }
            const std::string sql =
                "UPDATE person_la_memberships plm "
                "   SET la_amount_owed_cents = v.owed_cents,"
                "       la_amount_paid_cents = v.paid_cents,"
                "       la_payment_status    = NULLIF(v.pay_status, ''),"
                "       months_overdue       = v.months_overdue,"
                "       la_snapshot_at       = now(),"
                "       next_due_at = CASE"
                "         WHEN plm.next_due_at      IS NOT NULL THEN plm.next_due_at"
                "         WHEN plm.la_registered_at IS NULL     THEN NULL"
                "         ELSE (first_friday_of_month("
                "                 plm.la_registered_at + interval '1 month'"
                "               ))::timestamptz"
                "       END,"
                "       next_due_source = CASE"
                "         WHEN plm.next_due_source  IS NOT NULL THEN plm.next_due_source"
                "         WHEN plm.la_registered_at IS NULL     THEN NULL"
                "         ELSE 'la_seed'"
                "       END,"
                "       next_due_updated_at = CASE"
                "         WHEN plm.next_due_at      IS NOT NULL THEN plm.next_due_updated_at"
                "         WHEN plm.la_registered_at IS NULL     THEN plm.next_due_updated_at"
                "         ELSE now()"
                "       END "
                "  FROM (VALUES " + valuesSql.str() + ") AS v(reg_id, owed_cents, paid_cents, pay_status, months_overdue) "
                " WHERE plm.la_registration_id = v.reg_id "
                "   AND plm.ended_at IS NULL";
            db->query(sql);
        } catch (const std::exception& e) {
            std::cerr << "[la-sync program=" << programId
                      << "] bulk snapshot/seed failed for "
                      << pendingSnaps.size() << " row(s): "
                      << e.what() << std::endl;
        }
    }

    // End-of-sync sweep: close any OPEN membership rows for this program
    // whose person is no longer in the "still a member" set.  This is
    // what makes the sync AUTHORITATIVE — the DB after sync reflects
    // exactly the LA console for this program at this moment.
    linker.closeStaleMemberships(static_cast<long long>(programId), out.activeUserIds);
    // 🔗 Skips now linked (by this pass or by hand) tick their to-do off (mig 5297).
    try { Database::getInstance()->query("SELECT fh_la_sync_resolve_linked()"); }
    catch (const std::exception& e) {
        std::cerr << "[la-sync program=" << programId << "] skip resolve failed: " << e.what() << std::endl;
    }

    const auto tDone = std::chrono::steady_clock::now();
    const auto fetchMs = std::chrono::duration_cast<std::chrono::milliseconds>(tFetch - t0).count();
    const auto dbMs    = std::chrono::duration_cast<std::chrono::milliseconds>(tDone  - tFetch).count();
    const auto totalMs = std::chrono::duration_cast<std::chrono::milliseconds>(tDone  - t0).count();
    std::cerr << "[la-sync program=" << programId
              << "] recs=" << out.recs.size()
              << " active=" << out.activeUserIds.size()
              << " steady=" << unchanged.size()
              << " fetch=" << fetchMs << "ms"
              << " db=" << dbMs << "ms"
              << " total=" << totalMs << "ms"
              << std::endl;

    return out;
}
