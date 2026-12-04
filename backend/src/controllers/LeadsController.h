#pragma once
#include <optional>
#include <string>
#include "../core/Controller.h"

// ────────────────────────────────────────────────────────────────────────────
// LeadsController — REST surface for the Leads page (admin tool that
// triages Meta lead-form responses into contact attempts and youth /
// adult roster placeholders).
//
// Routes (mounted at prefix "/api/leads"):
//   POST   /api/leads/sync                refresh-from-Meta + return report
//   POST   /api/leads/refresh-ad-status    live Meta ad-status pull -> upserts
//                                          lead_forms (migration 282) so the
//                                          Active/Inactive pills below have a
//                                          fresh set to filter against
//   GET    /api/leads?status=active|inactive|all
//                                          DB-only list with per-row contact
//                                          agg, filtered by lead_forms via
//                                          Lead::listAll(formStatus).
//                                          Omitting status means "all", so
//                                          existing callers (e.g. the
//                                          LeagueApps-sync sidecar) are
//                                          unaffected.
//   GET    /api/leads/new                 {leads:[{id,name,form_id,created_at}]}
//                                          new + never contacted on a live
//                                          ad's form — the 🚦 band's box
//   POST   /api/leads/:id/contact         log a text/email/whatsapp/call send
//   GET    /api/leads/:id/contacts        recent touches for one lead (audit)
//   DELETE /api/leads/:id/contacts/:cid   remove an accidental touch (+ siblings)
//   GET    /api/leads/contact-stats       per-lead + windowed aggregates
//   GET    /api/leads/next-pickup         next upcoming Pickup chat_event
//   GET    /api/leads/:id/vcard           vCard download (self/parent/player/
//                                                         youth-pair)
//   POST   /api/leads/:id/mark-converted  manual signed-up flag (set)
//   DELETE /api/leads/:id/mark-converted  clear the flag (undo)
//   POST   /api/leads/:id/mark-dead       closed-lost flag (set)
//   DELETE /api/leads/:id/mark-dead       clear the flag (revive)
//   POST   /api/leads/:id/status-override manual lifecycle color override
//                                          body: {status: 'new'|'responded'|
//                                                 'signedup'|'dead'|null}
//                                          null clears the override.
//   POST   /api/leads/guest-signup        PUBLIC (no auth) — form-post
//                                          landing at /pickup.  Body:
//                                          {name, phone?, email?, ad?,
//                                           age_group?, gender?, experience?,
//                                           position?, notes?}.  Requires
//                                          name AND (phone OR email).
//                                          Inserts a leads row with
//                                          form_id='pickup-funnel',
//                                          leadgen_id='guest-<epoch>-<rand>'.
//
// All routes are bearer-presence gated.  The contact handler additionally
// decodes the JWT payload (no signature verify) to extract `userId` so
// `lead_contacts.contacted_by` matches the Node behavior.
// The guest-signup route is the sole exception — deliberately public so
// Meta ads can send unauthenticated traffic straight to the funnel.
// ────────────────────────────────────────────────────────────────────────────
class LeadsController : public Controller {
public:
    LeadsController() = default;
    ~LeadsController() override = default;

    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    Response handleSync             (const Request& request);
    // POST /api/leads/refresh-ad-status — live MetaAdsService::
    // fetchAdFormStatuses() pull, folded into LeadForm::replaceActive()
    // (a form counts as active if ANY ad row for it comes back ACTIVE).
    // No LaSyncMap dependency — registered as a plain router.post, not
    // through laGet.
    Response handleRefreshAdStatus  (const Request& request);
    // GET /api/leads' member_status column (per row) checks
    // person_la_memberships directly (§ enforce-la-sync.sh STRICT rule)
    // to flag leads who already joined. Routed through laGet(dynamic,
    // allLaProgramIds) — same pattern as /unjoined-members — so that
    // check runs against freshly-synced membership state instead of
    // whatever was last cached. The handler reads exclusively from
    // Postgres; the LaSyncMap param is unused, marked (void).
    Response handleList             (const Request& request, const LaSyncMap& sync);
    // GET /api/leads/new — 🎯 the 🚦 band's "New leads" box (mig 1646).
    // DB only, no LA sync: it runs on every app open.
    Response handleNewWaiting       (const Request& request);
    Response handleLogContact       (const Request& request);
    Response handleListContacts     (const Request& request);
    Response handleDeleteContact    (const Request& request);
    Response handleContactStats     (const Request& request);
    Response handleNextPickup       (const Request& request);
    Response handleCoachCopy        (const Request& request);
    // NOTE: /unjoined-members is registered via laGet(dynamic) so LA
    // membership is freshly synced (persons + aliases +
    // person_la_memberships + person_emails + person_phones) before this
    // handler ever runs.  The handler therefore reads exclusively from
    // Postgres — no LA fetch inside.  The LaSyncMap param is unused
    // (handler doesn't need per-program metadata); marked (void).
    Response handleUnjoinedMembers  (const Request& request, const LaSyncMap& sync);
    // /analytics also depends on LA membership state (via MensRoster
    // + YouthRoster::run, which now accept pre-synced recs).  Routed
    // through laGet(dynamic) — resolver returns {mens, boys, girls}
    // program IDs; framework runs LaProgramSync on each in parallel
    // BEFORE this handler; the handler forwards the recs to the model
    // runs.  Womens/pickup programs are NOT included: analytics only
    // cross-references leads against the mens + youth rosters.
    Response handleAnalytics        (const Request& request, const LaSyncMap& sync);
    Response handleVcard            (const Request& request);
    Response handleMarkConverted    (const Request& request);
    Response handleUnmarkConverted  (const Request& request);
    Response handleMarkDead         (const Request& request);
    Response handleUnmarkDead       (const Request& request);
    Response handleSetStatusOverride(const Request& request);
    Response handleGuestSignup      (const Request& request);

    // Auth helpers.
    static std::optional<int>  extractUserIdJwt (const Request& request);

    // /api/leads/:id/{contact,contacts,vcard,mark-converted,mark-dead,status-override}
    static bool extractLeadId   (const std::string& path, int& leadId);
    // /api/leads/:id/contacts/<cid>
    static bool extractContactId(const std::string& path, int& contactId);
};
