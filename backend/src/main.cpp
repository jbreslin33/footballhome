#include <iostream>
#include <thread>
#include <chrono>
#include <algorithm>
#include <curl/curl.h>
#include "core/BackgroundSync.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

#include "core/Router.h"
#include "core/Request.h"
#include "core/Response.h"
#include "core/ViewAs.h"
#include "database/Database.h"

#include "database/SqlFileLogger.h"
#include "controllers/AuthController.h"
#include "controllers/OAuthController.h"
#include "controllers/TeamController.h"
#include "controllers/TeamCoachController.h"
#include "controllers/TeamRosterController.h"
#include "controllers/TeamReconciliationController.h"
#include "controllers/MagicLinkAuthController.h"
#include "controllers/EventRsvpController.h"
#include "controllers/PersonOverrideController.h"
#include "controllers/PersonMergeController.h"
#include "controllers/PersonProfileController.h"
#include "controllers/EventController.h"
#include "controllers/DivisionController.h"
#include "controllers/AvailabilityController.h"
#include "controllers/SystemAdminController.h"
#include "controllers/TacticalBoardController.h"
#include "controllers/StatsController.h"
#include "controllers/ClubController.h"
#include "controllers/ClubLaPoolController.h"
#include "controllers/YouthRosterController.h"
#include "controllers/MensRosterController.h"
#include "controllers/BoysRosterController.h"
#include "controllers/WomensRosterController.h"
#include "controllers/PersonBillingController.h"
#include "controllers/PayReminderLogController.h"
#include "controllers/WelcomeController.h"
#include "controllers/ProrateController.h"
#include "controllers/NewMemberController.h"
#include "controllers/RsvpBoardController.h"
#include "controllers/PersonHealthController.h"
#include "controllers/PersonTeamsController.h"
#include "controllers/PersonSheetController.h"
#include "controllers/PersonTodoController.h"
#include "controllers/FlyerEmailController.h"
#include "controllers/FhTextsController.h"
#include "controllers/PersonSeesController.h"
#include "controllers/PracticeCriteriaController.h"
#include "controllers/JobsController.h"
#include "controllers/CoachScheduleController.h"
#include "controllers/AwardsController.h"
#include "controllers/FundraisingController.h"
#include "controllers/KitBoardController.h"
#include "controllers/FieldPlanController.h"
#include "controllers/FormationTacticsController.h"
#include "controllers/TacticPlansController.h"
#include "controllers/PhoneRelayController.h"
#include "controllers/PaperPagesController.h"
#include "controllers/GameRosterController.h"
#include "controllers/LockupController.h"
#include "controllers/AttendanceCallController.h"
#include "controllers/RosterWatchController.h"
#include "controllers/ClubLogoController.h"
#include "controllers/ClubFileController.h"
#include "controllers/InvoiceController.h"
#include "controllers/FinancesController.h"
#include "controllers/FilmController.h"
#include "controllers/PyramidController.h"
#include "controllers/WeatherController.h"
#include "controllers/TicketsController.h"
#include "services/TicketOrderSync.h"
#include "controllers/CarpoolController.h"
#include "controllers/MatchPlanController.h"
#include "controllers/TacticalLiveController.h"
#include "controllers/FinesController.h"
#include "controllers/VolunteerController.h"
#include "controllers/CoachingBooksController.h"
#include "controllers/RulesController.h"
#include "controllers/FilmAnalysisController.h"
#include "controllers/ExercisesController.h"
#include "controllers/SessionPlansController.h"
#include "controllers/ProposalsController.h"
#include "controllers/OnboardingController.h"
#include "controllers/LeagueEntryController.h"
#include "controllers/StudyController.h"
#include "controllers/ScheduleLinksController.h"
#include "controllers/CupRosterController.h"
#include "controllers/RosterSheetController.h"
#include "controllers/SmsOptInBoardController.h"
#include "controllers/ContactsController.h"
#include "controllers/LineupDraftController.h"
#include "controllers/ContactDraftsController.h"
#include "controllers/OfficialRosterController.h"
#include "controllers/GameMessageController.h"
#include "controllers/OpponentsController.h"
#include "controllers/ScheduleReleaseController.h"
#include "controllers/PaymentsController.h"
#include "controllers/ChargeFlagsController.h"
#include "controllers/AdminLaBackfillController.h"
#include "controllers/LeadsController.h"
#include "controllers/LeadsWebhookController.h"
#include "controllers/AdsController.h"
#include "controllers/StreamController.h"
#include "controllers/EligibilityController.h"
#include "controllers/SocialController.h"
#include "controllers/PublicController.h"
#include "controllers/OrganizationController.h"
#include "controllers/MatchSeriesController.h"
#include "controllers/MyController.h"
#include "controllers/PushController.h"
#include "controllers/MessageTemplateController.h"
#include "controllers/MenuController.h"
#include "controllers/CalendarController.h"
#include "controllers/ReportsController.h"
#include "controllers/SimLobbyController.h"
#include "controllers/SimDebugController.h"
#include "controllers/TrailTestController.h"
#include "orchestration/SimOrchestrator.h"
#include "orchestration/SimPool.h"
#include "orchestration/SimReaper.h"
#include "core/HttpClient.h"
#include "services/MetaLeadsService.h"
#include "services/LineupNotificationHub.h"
#include "services/LaSyncScheduler.h"
#include "services/LockupScheduler.h"
#include "services/AttendanceCallScheduler.h"
#include "services/TodoCallScheduler.h"
#include "services/SyncAlertScheduler.h"
#include "models/ClubLogo.h"
#include "models/LeagueLogo.h"
#include "services/ClubLogoSearchScheduler.h"

class HttpServer {
private:
    int server_fd_;
    int port_;
    Router router_;
    Database* db_;
    
    // Controllers
    std::shared_ptr<AuthController> auth_controller_;
    std::shared_ptr<MagicLinkAuthController> magic_link_auth_controller_;
    std::shared_ptr<EventRsvpController> event_rsvp_controller_;
    std::shared_ptr<OAuthController> oauth_controller_;
    std::shared_ptr<TeamController> team_controller_;
    std::shared_ptr<TeamCoachController> team_coach_controller_;
    std::shared_ptr<TeamRosterController> team_roster_controller_;
    std::shared_ptr<TeamReconciliationController> team_reconciliation_controller_;
    std::shared_ptr<PersonOverrideController> person_override_controller_;
    std::shared_ptr<PersonMergeController> person_merge_controller_;
    std::shared_ptr<PersonProfileController> person_profile_controller_;
    std::shared_ptr<EventController> event_controller_;
    std::shared_ptr<DivisionController> division_controller_;
    std::shared_ptr<AvailabilityController> availability_controller_;
    std::shared_ptr<SystemAdminController> system_admin_controller_;
    std::shared_ptr<TacticalBoardController> tactical_board_controller_;
    std::shared_ptr<StatsController> stats_controller_;
    std::shared_ptr<ClubController> club_controller_;
    std::shared_ptr<ClubLaPoolController> club_la_pool_controller_;
    std::shared_ptr<YouthRosterController> youth_roster_controller_;
    std::shared_ptr<MensRosterController> mens_roster_controller_;
    std::shared_ptr<BoysRosterController> boys_roster_controller_;
    std::shared_ptr<WomensRosterController> womens_roster_controller_;
    std::shared_ptr<PersonBillingController> person_billing_controller_;
    std::shared_ptr<PayReminderLogController> pay_reminder_log_controller_;
    std::shared_ptr<WelcomeController> welcome_controller_;
    std::shared_ptr<ProrateController> prorate_controller_;
    std::shared_ptr<NewMemberController> new_member_controller_;
    std::shared_ptr<RsvpBoardController> rsvp_board_controller_;
    std::shared_ptr<PersonHealthController> person_health_controller_;
    std::shared_ptr<PersonTeamsController> person_teams_controller_;
    std::shared_ptr<PersonSheetController> person_sheet_controller_;
    std::shared_ptr<PersonTodoController> person_todo_controller_;
    std::shared_ptr<FlyerEmailController> flyer_email_controller_;
    std::shared_ptr<FhTextsController> fh_texts_controller_;
    std::shared_ptr<PersonSeesController> person_sees_controller_;
    std::shared_ptr<PracticeCriteriaController> practice_criteria_controller_;
    std::shared_ptr<JobsController> jobs_controller_;
    std::shared_ptr<CoachScheduleController> coach_schedule_controller_;
    std::shared_ptr<AwardsController> awards_controller_;
    std::shared_ptr<FundraisingController> fundraising_controller_;
    std::shared_ptr<KitBoardController> kit_board_controller_;
    std::shared_ptr<FieldPlanController> field_plan_controller_;
    std::shared_ptr<FormationTacticsController> formation_tactics_controller_;
    std::shared_ptr<TacticPlansController> tactic_plans_controller_;
    std::shared_ptr<PhoneRelayController> phone_relay_controller_;
    std::shared_ptr<PaperPagesController> paper_pages_controller_;
    std::shared_ptr<GameRosterController> game_roster_controller_;
    std::shared_ptr<LockupController> lockup_controller_;
    std::shared_ptr<AttendanceCallController> attendance_call_controller_;
    std::shared_ptr<RosterWatchController> roster_watch_controller_;   // #dual-rostering (mig 1774)
    std::shared_ptr<ClubLogoController> club_logo_controller_;
    std::shared_ptr<ClubFileController> club_file_controller_;
    std::shared_ptr<InvoiceController> invoice_controller_;
    std::shared_ptr<FinancesController> finances_controller_;
    std::shared_ptr<FilmController> film_controller_;
    std::shared_ptr<PyramidController> pyramid_controller_;
    std::shared_ptr<WeatherController> weather_controller_;
    std::shared_ptr<TicketsController> tickets_controller_;
    std::shared_ptr<CarpoolController> carpool_controller_;
    std::shared_ptr<MatchPlanController> match_plan_controller_;
    std::shared_ptr<TacticalLiveController> tactical_live_controller_;
    std::shared_ptr<FinesController> fines_controller_;
    std::shared_ptr<VolunteerController> volunteer_controller_;
    std::shared_ptr<CoachingBooksController> coaching_books_controller_;   // 📚 mig 1928
    std::shared_ptr<RulesController> rules_controller_;   // 📋 mig 4002
    std::shared_ptr<FilmAnalysisController> film_analysis_controller_;     // 🎥 mig 1993
    std::shared_ptr<ExercisesController> exercises_controller_;     // 🏋️ mig 2191
    std::shared_ptr<SessionPlansController> session_plans_controller_;     // 🗓 mig 5020
    std::shared_ptr<ProposalsController> proposals_controller_;
    std::shared_ptr<OnboardingController> onboarding_controller_;
    std::shared_ptr<LeagueEntryController> league_entry_controller_;
    std::shared_ptr<StudyController> study_controller_;   // 🎓 mig 1937
    std::shared_ptr<ScheduleLinksController> schedule_links_controller_;
    std::shared_ptr<CupRosterController> cup_roster_controller_;
    std::shared_ptr<RosterSheetController> roster_sheet_controller_;
    std::shared_ptr<SmsOptInBoardController> sms_opt_in_board_controller_;
    std::shared_ptr<ContactsController> contacts_controller_;
    std::shared_ptr<LineupDraftController> lineup_draft_controller_;
    std::shared_ptr<ContactDraftsController> contact_drafts_controller_;
    std::shared_ptr<OfficialRosterController> official_roster_controller_;
    std::shared_ptr<GameMessageController> game_message_controller_;
    std::shared_ptr<OpponentsController> opponents_controller_;
    std::shared_ptr<ScheduleReleaseController> schedule_release_controller_;
    std::shared_ptr<PaymentsController> payments_controller_;
    std::shared_ptr<ChargeFlagsController> charge_flags_controller_;
    std::shared_ptr<AdminLaBackfillController> admin_la_backfill_controller_;
    std::shared_ptr<LeadsController> leads_controller_;
    std::shared_ptr<LeadsWebhookController> leads_webhook_controller_;
    std::shared_ptr<AdsController> ads_controller_;
    std::shared_ptr<StreamController> stream_controller_;
    std::shared_ptr<EligibilityController> eligibility_controller_;
    std::shared_ptr<SocialController> social_controller_;
    std::shared_ptr<PublicController> public_controller_;
    std::shared_ptr<OrganizationController> organization_controller_;
    std::shared_ptr<MatchSeriesController> match_series_controller_;
    std::shared_ptr<MyController> my_controller_;
    std::shared_ptr<PushController> push_controller_;
    std::shared_ptr<MessageTemplateController> message_template_controller_;
    std::shared_ptr<MenuController> menu_controller_;
    std::shared_ptr<CalendarController> calendar_controller_;
    std::shared_ptr<ReportsController> reports_controller_;
    std::shared_ptr<SimLobbyController> sim_lobby_controller_;
    std::shared_ptr<SimDebugController> sim_debug_controller_;
    std::shared_ptr<TrailTestController> trail_test_controller_;

    // §21.7 item 1 step 5E — warm-daemon pool bundle. Owns the
    // long-lived HttpClient + SimOrchestrator + SimPool trio needed
    // by the pool's background refill thread. Populated in
    // initialize() only when FH_SIM_ORCHESTRATOR_ENABLED=1 AND
    // FH_SIM_POOL_SIZE > 0; stays nullptr otherwise (default state,
    // matches pre-5E behavior). Ordered AFTER controllers so the
    // destructor tears the bundle down BEFORE the controllers so
    // sim_lobby_controller_->setSimPool(nullptr) fires while the
    // controller shared_ptr is still alive. The bundle's own dtor
    // runs pool.~SimPool() → SimPool::stop() → joins refill thread
    // before orch/http go out of scope, so refill's spawnWarm can't
    // dangle-deref the orchestrator's HttpClient reference.
    struct SimPoolBundle {
        HttpClient http;
        fh::orchestration::SimOrchestrator orch;
        fh::orchestration::SimPool pool;

        SimPoolBundle(fh::orchestration::SimOrchestratorConfig ocfg,
                      fh::orchestration::SimPoolConfig pcfg)
            : http()
            , orch(std::move(ocfg), http)
            , pool(std::move(pcfg), orch) {}
    };
    std::unique_ptr<SimPoolBundle> sim_pool_bundle_;

public:
    HttpServer(int port = 3001) : port_(port) {
        db_ = Database::getInstance();
        auth_controller_ = std::make_shared<AuthController>();
        magic_link_auth_controller_ = std::make_shared<MagicLinkAuthController>();
        event_rsvp_controller_ = std::make_shared<EventRsvpController>();
        oauth_controller_ = std::make_shared<OAuthController>();
        team_controller_ = std::make_shared<TeamController>();
        team_coach_controller_ = std::make_shared<TeamCoachController>();
        team_roster_controller_ = std::make_shared<TeamRosterController>();
        team_reconciliation_controller_ = std::make_shared<TeamReconciliationController>();
        person_override_controller_ = std::make_shared<PersonOverrideController>();
        person_merge_controller_ = std::make_shared<PersonMergeController>();
        person_profile_controller_ = std::make_shared<PersonProfileController>();
        event_controller_ = std::make_shared<EventController>();
        division_controller_ = std::make_shared<DivisionController>();
        availability_controller_ = std::make_shared<AvailabilityController>();
        system_admin_controller_ = std::make_shared<SystemAdminController>();
        tactical_board_controller_ = std::make_shared<TacticalBoardController>();
        stats_controller_ = std::make_shared<StatsController>();
        club_controller_ = std::make_shared<ClubController>();
        club_la_pool_controller_ = std::make_shared<ClubLaPoolController>();
        youth_roster_controller_ = std::make_shared<YouthRosterController>();
        mens_roster_controller_  = std::make_shared<MensRosterController>();
        boys_roster_controller_  = std::make_shared<BoysRosterController>();
        womens_roster_controller_ = std::make_shared<WomensRosterController>();
        person_billing_controller_ = std::make_shared<PersonBillingController>();
        pay_reminder_log_controller_ = std::make_shared<PayReminderLogController>();
        welcome_controller_ = std::make_shared<WelcomeController>();
        prorate_controller_ = std::make_shared<ProrateController>();
        new_member_controller_ = std::make_shared<NewMemberController>();
        rsvp_board_controller_ = std::make_shared<RsvpBoardController>();
        person_health_controller_ = std::make_shared<PersonHealthController>();
        person_teams_controller_ = std::make_shared<PersonTeamsController>();
        person_sheet_controller_ = std::make_shared<PersonSheetController>();
        person_todo_controller_ = std::make_shared<PersonTodoController>();
        flyer_email_controller_ = std::make_shared<FlyerEmailController>();
        fh_texts_controller_ = std::make_shared<FhTextsController>();
        person_sees_controller_ = std::make_shared<PersonSeesController>();
        practice_criteria_controller_ = std::make_shared<PracticeCriteriaController>();
        jobs_controller_ = std::make_shared<JobsController>();
        coach_schedule_controller_ = std::make_shared<CoachScheduleController>();
        awards_controller_ = std::make_shared<AwardsController>();
        fundraising_controller_ = std::make_shared<FundraisingController>();
        kit_board_controller_ = std::make_shared<KitBoardController>();
        field_plan_controller_ = std::make_shared<FieldPlanController>();
        formation_tactics_controller_ = std::make_shared<FormationTacticsController>();
        tactic_plans_controller_ = std::make_shared<TacticPlansController>();
        phone_relay_controller_ = std::make_shared<PhoneRelayController>();
        paper_pages_controller_ = std::make_shared<PaperPagesController>();
        game_roster_controller_ = std::make_shared<GameRosterController>();
        lockup_controller_ = std::make_shared<LockupController>();
        attendance_call_controller_ = std::make_shared<AttendanceCallController>();
        roster_watch_controller_ = std::make_shared<RosterWatchController>();
        club_logo_controller_ = std::make_shared<ClubLogoController>();
        club_file_controller_ = std::make_shared<ClubFileController>();
        invoice_controller_ = std::make_shared<InvoiceController>();
        finances_controller_ = std::make_shared<FinancesController>();
        film_controller_ = std::make_shared<FilmController>();
        pyramid_controller_ = std::make_shared<PyramidController>();
        weather_controller_ = std::make_shared<WeatherController>();
        tickets_controller_ = std::make_shared<TicketsController>();
        carpool_controller_ = std::make_shared<CarpoolController>();
        match_plan_controller_ = std::make_shared<MatchPlanController>();
        tactical_live_controller_ = std::make_shared<TacticalLiveController>();
        fines_controller_ = std::make_shared<FinesController>();
        volunteer_controller_ = std::make_shared<VolunteerController>();
        coaching_books_controller_ = std::make_shared<CoachingBooksController>();
        rules_controller_ = std::make_shared<RulesController>();
        film_analysis_controller_ = std::make_shared<FilmAnalysisController>();
        exercises_controller_ = std::make_shared<ExercisesController>();
        session_plans_controller_ = std::make_shared<SessionPlansController>();
        proposals_controller_ = std::make_shared<ProposalsController>();
        onboarding_controller_ = std::make_shared<OnboardingController>();
        league_entry_controller_ = std::make_shared<LeagueEntryController>();
        study_controller_ = std::make_shared<StudyController>();
        schedule_links_controller_ = std::make_shared<ScheduleLinksController>();
        cup_roster_controller_ = std::make_shared<CupRosterController>();
        roster_sheet_controller_ = std::make_shared<RosterSheetController>();
        sms_opt_in_board_controller_ = std::make_shared<SmsOptInBoardController>();
        contacts_controller_ = std::make_shared<ContactsController>();
        lineup_draft_controller_ = std::make_shared<LineupDraftController>();
        contact_drafts_controller_ = std::make_shared<ContactDraftsController>();
        official_roster_controller_ = std::make_shared<OfficialRosterController>();
        game_message_controller_ = std::make_shared<GameMessageController>();
        opponents_controller_ = std::make_shared<OpponentsController>();
        schedule_release_controller_ = std::make_shared<ScheduleReleaseController>();
        payments_controller_ = std::make_shared<PaymentsController>();
        charge_flags_controller_ = std::make_shared<ChargeFlagsController>();
        admin_la_backfill_controller_ = std::make_shared<AdminLaBackfillController>();
        leads_controller_ = std::make_shared<LeadsController>();
        leads_webhook_controller_ = std::make_shared<LeadsWebhookController>();
        ads_controller_ = std::make_shared<AdsController>();
        stream_controller_ = std::make_shared<StreamController>();
        eligibility_controller_ = std::make_shared<EligibilityController>();
        social_controller_ = std::make_shared<SocialController>();
        public_controller_ = std::make_shared<PublicController>();
        organization_controller_ = std::make_shared<OrganizationController>();
        match_series_controller_ = std::make_shared<MatchSeriesController>();
        my_controller_ = std::make_shared<MyController>();
        push_controller_ = std::make_shared<PushController>();
        message_template_controller_ = std::make_shared<MessageTemplateController>();
        menu_controller_ = std::make_shared<MenuController>();
        calendar_controller_ = std::make_shared<CalendarController>();
        reports_controller_ = std::make_shared<ReportsController>();
        sim_lobby_controller_ = std::make_shared<SimLobbyController>();
        sim_debug_controller_ = std::make_shared<SimDebugController>();
        trail_test_controller_ = std::make_shared<TrailTestController>();
    }
    
    bool initialize() {
        std::cout << "🚀 Football Home Server Starting..." << std::endl;
        
        // Initialize SQL file logger
        SqlFileLogger::initialize();

        // Initialize database
        if (!db_->connect()) {
            std::cerr << "❌ Failed to connect to database" << std::endl;
            return false;
        }
        
        // Setup routes
        setupRoutes();
        
        // Start background schedulers
        // Keep every LA program's last sync in memory from boot, so the
        // first page after a deploy draws without waiting on LeagueApps.
        Controller::warmLaCache();
        social_controller_->startScheduler();

        // LA membership sync (2026-08-30) — previously ran ONLY when an
        // admin opened a roster screen or clicked "Sync Memberships,"
        // which meant a program nobody happened to view could sit stale
        // indefinitely even though LA is the club's source of truth for
        // membership. Runs every 5 minutes regardless of screen traffic;
        // see LaSyncScheduler.h.
        LaSyncScheduler::getInstance().start();

        // Facility lock-up check-in (migration 421, owner 2026-09-24): prompts
        // the closers when the night's last event ends, chases the escalation
        // people by email / text / call past the deadline.  See LockupScheduler.h.
        LockupScheduler::getInstance().start();
        // 📞 Practice attendance calls (mig 1277): Going coaches get rung from
        // halfway until every Going player is marked.
        AttendanceCallScheduler::getInstance().start();
        TodoCallScheduler::getInstance().start();   // 📞 mig 1944: the daily to-do call
        SyncAlertScheduler::getInstance().start();  // 🛟 mig 5410: failed off-site backup → e-mail + to-do
        // Club crests (mig 428): pull the hand-placed /images files into
        // club_logos once, then rewrite any cached file missing on disk.
        try { ClubLogo logos; logos.importLegacy(); logos.materialize(); }
        catch (const std::exception& e) { std::cerr << "ClubLogo startup: " << e.what() << std::endl; }
        try { LeagueLogo leagues; leagues.importLegacy(); leagues.materialize(); }
        catch (const std::exception& e) { std::cerr << "LeagueLogo startup: " << e.what() << std::endl; }
        // Web search for crests of opponents nothing matches (mig 432).
        ClubLogoSearchScheduler::getInstance().start();
        // 🎟 LeagueApps ticket orders → tickets every five minutes (mig 1886).
        TicketOrderSync::startLoop();

        // Phase 13 — start the LISTEN fh_lineups pump.  Spawns one thread
        // that owns a dedicated pqxx::connection and fans NOTIFY payloads
        // out to every /api/stream subscriber.  Reconnects with backoff on
        // any pqxx error.
        LineupNotificationHub::getInstance().start(
            LineupNotificationHub::defaultConnString());

        // Validate Meta Lead-Ads token in the background.  Failure leaves
        // /api/leads/sync in degraded mode (the controller still returns
        // 502 with per-form errors) but the rest of the server runs.
        std::thread([]() {
            try { MetaLeadsService::getInstance().validateToken(); }
            catch (const std::exception& e) {
                std::cerr << "MetaLeadsService::validateToken threw: "
                          << e.what() << std::endl;
            }
        }).detach();

        // Slice 14.1 — SimOrchestrator podman-surface boot smoke check.
        //
        // Non-fatal: if FH_SIM_ORCHESTRATOR_ENABLED is unset/0 we log a
        // one-liner and move on. If it's on but the podman socket isn't
        // reachable, we log a warning and continue booting — the
        // orchestrator's callers (SimLobbyController.handleCreateMatch,
        // coming in slice 14.3) are what actually gate on this. Boot
        // must never fail on orchestrator init because in a production
        // deploy the socket may be intentionally unmounted.
        //
        // Local scope: HttpClient is stateless-per-call and no
        // controller depends on SimOrchestrator yet (that comes with
        // 14.3), so we don't promote either to a HttpServer member here.
        {
            HttpClient probe;
            fh::orchestration::SimOrchestrator orchestrator(
                fh::orchestration::loadConfigFromEnv(), probe);
            auto ping = orchestrator.pingPodman();
            if (ping.ok) {
                std::cout << "[sim-orchestrator] podman ready — version "
                          << ping.podman_version
                          << " (api " << ping.api_version << ") via "
                          << orchestrator.config().podman_socket_path
                          << std::endl;
            } else if (!orchestrator.config().enabled) {
                std::cout << "[sim-orchestrator] disabled "
                             "(FH_SIM_ORCHESTRATOR_ENABLED=0)" << std::endl;
            } else {
                std::cerr << "[sim-orchestrator] WARNING podman probe failed: "
                          << ping.error
                          << " — multi-match orchestration will error at "
                             "match-create time. Socket path: "
                          << orchestrator.config().podman_socket_path
                          << std::endl;
            }
        }

        // Slice 14.6 — start the reaper. Runs a synchronous startup
        // sweep (cleaning up detritus from any previous backend crash)
        // BEFORE the socket accepts connections, then spawns the
        // 5-minute-interval background thread. No-op when the
        // orchestrator feature flag is off. See SimReaper.h for the
        // reconciliation contract.
        fh::orchestration::SimReaper::getInstance().start();

        // §21.7 item 1 step 5E — wire the warm-daemon pool.
        //
        // Sourced from FH_SIM_ORCHESTRATOR_ENABLED (must be true) +
        // FH_SIM_POOL_SIZE (int > 0). When either gate is off, no
        // bundle is constructed and SimLobbyController's pool_ stays
        // nullptr, so handleCreateMatch's pool-first branch is inert
        // and behavior is byte-equivalent to pre-5E.
        //
        // When on: constructs SimPoolBundle{HttpClient, SimOrchestrator,
        // SimPool}, starts the pool's refill thread, then attaches the
        // pool to sim_lobby_controller_ so incoming
        // POST /api/sim/matches requests try pool.take() first before
        // falling back to launchMatch (5D).
        //
        // NO orphan warm-container cleanup at boot in this slice —
        // if the previous backend left `footballhome_sim_warm_*`
        // containers around, spawnWarm collisions log-and-back-off
        // in the refill thread (SimPool.cpp) and the pool self-heals
        // within refill_wake_interval once ops manually reaps the
        // orphans OR the auto-bumped warm_id counter skips past
        // them. Explicit boot-time reap deferred to a follow-up
        // slice — the first-flip production deploy should verify
        // `sudo podman ps --filter name=footballhome_sim_warm_` is
        // empty before enabling FH_SIM_POOL_SIZE.
        {
            auto orch_cfg = fh::orchestration::loadConfigFromEnv();
            auto pool_cfg = fh::orchestration::loadSimPoolConfigFromEnv();
            if (orch_cfg.enabled && pool_cfg.target_size > 0) {
                sim_pool_bundle_ = std::make_unique<SimPoolBundle>(
                    std::move(orch_cfg), std::move(pool_cfg));
                sim_pool_bundle_->pool.start();
                sim_lobby_controller_->setSimPool(&sim_pool_bundle_->pool);
                std::cout << "[sim-pool] wired target_size="
                          << sim_pool_bundle_->pool.config().target_size
                          << " refill_wake_interval_ms="
                          << sim_pool_bundle_->pool.config()
                                 .refill_wake_interval.count()
                          << " refill_backoff_on_error_ms="
                          << sim_pool_bundle_->pool.config()
                                 .refill_backoff_on_error.count()
                          << " — refill thread started" << std::endl;
            } else if (!orch_cfg.enabled) {
                std::cout << "[sim-pool] disabled "
                             "(FH_SIM_ORCHESTRATOR_ENABLED unset)"
                          << std::endl;
            } else {
                std::cout << "[sim-pool] disabled "
                             "(FH_SIM_POOL_SIZE=0)"
                          << std::endl;
            }
        }

        // Create socket
        if (!createSocket()) {
            return false;
        }
        
        std::cout << "✅ Server initialized successfully on port " << port_ << std::endl;
        return true;
    }
    
    void run() {
        std::cout << "🎯 Server listening on http://localhost:" << port_ << std::endl;
        std::cout << "📋 Available endpoints:" << std::endl;
        router_.printRoutes();
        
        while (true) {
            handleClient();
        }
    }
    
    ~HttpServer() {
        // §21.7 item 1 step 5E — pool teardown.
        //
        // In production the socket loop in run() is infinite and
        // SIGTERM kills the process before this dtor fires — this
        // path is exercised by tests and clean-exit codepaths only.
        // For those cases we:
        //   1. Detach the pool from the controller FIRST so any
        //      in-flight handleCreateMatch reading pool_ observes
        //      nullptr (it treats that as "pool disabled" and takes
        //      the launchMatch fallback branch).
        //   2. Drain any warm slots the pool still holds via
        //      orch.stopMatch(). Skipping this leaves the containers
        //      running as orphans until the next backend boot's
        //      operator-driven cleanup — correct but sloppy.
        //   3. Let sim_pool_bundle_'s dtor run pool.~SimPool() which
        //      joins the refill thread; then orch + http go out of
        //      scope in the right order.
        if (sim_lobby_controller_) {
            sim_lobby_controller_->setSimPool(nullptr);
        }
        if (sim_pool_bundle_) {
            while (auto slot = sim_pool_bundle_->pool.take()) {
                fh::orchestration::StopOptions so;
                so.container_id = slot->container_id;
                so.grace_seconds = 5;
                (void)sim_pool_bundle_->orch.stopMatch(so);
            }
            sim_pool_bundle_->pool.stop();
        }

        if (server_fd_ >= 0) {
            close(server_fd_);
        }
        if (db_) {
            db_->disconnect();
        }
    }

private:
    void setupRoutes() {
        // Register controllers
        router_.useController("/api/auth/google", oauth_controller_);
        // Magic-link / cookie session controller registered BEFORE the
        // legacy AuthController so that /api/auth/me and /api/auth/logout
        // resolve to the FH-native cookie semantics (Phase 4) instead of
        // the older bearer/email-password handlers.  The legacy ones
        // (login, register, me/roles, user/teams, ...) stay reachable
        // because their paths don't collide.
        router_.useController("/api/auth", magic_link_auth_controller_);
        // Short sign-in links in texts: /api/m/<token> → verify.
        {
            auto ml = magic_link_auth_controller_;
            router_.get("/api/m/:token", [ml](const Request& r) { return ml->handleShort(r); });
        }
        router_.useController("/api/auth", auth_controller_);
        router_.useController("/api/auth/google", oauth_controller_);
        router_.useController("/api/teams", team_controller_);
        router_.useController("/api/teams", team_coach_controller_);
        router_.useController("/api/teams", team_roster_controller_);
        router_.useController("/api/teams", team_reconciliation_controller_);
        router_.useController("/api/persons", person_override_controller_);
        router_.useController("/api/persons", person_merge_controller_);
        // GET /api/persons/la/:leagueAppsUserId — universal person profile
        // that powers the drill-down PersonScreen (2026-07-13).
        router_.useController("/api/persons", person_profile_controller_);
        // FH-native cookie-authed event + RSVP surface registered
        // BEFORE the legacy EventController so /api/events/:chatEventId
        // resolves here (chat_events table) instead of the older
        // /api/events/:eventId handler (deprecated internal `events`
        // table).  Phase 5.  (Its POST /api/rsvp was removed 2026-11-06.)
        router_.useController("/api", event_rsvp_controller_);
        router_.useController("/api/events", event_controller_);
        router_.useController("/api", division_controller_);
        router_.useController("/api", availability_controller_);
        router_.useController("/api/system-admin", system_admin_controller_);
        router_.useController("/api/tactical-boards", tactical_board_controller_);
        router_.useController("/api/stats", stats_controller_);
        // FH-native LA-pool list registered BEFORE the generic ClubController
        // so /api/clubs/:clubId/la-pool resolves here (Phase 6) instead of
        // the more generic club-detail handler.
        router_.useController("/api/clubs", club_la_pool_controller_);
        router_.useController("/api/clubs", club_controller_);
        // Phase 7 — youth-roster ported to C++.  Registered with the exact
        // path as prefix so there's no trailing-slash mismatch.
        router_.useController("/api/youth-roster", youth_roster_controller_);
        // Phase 8 — mens-roster (GET + /assign + /roster-status) ported to C++.
        router_.useController("/api/mens-roster", mens_roster_controller_);
        // Phase 2 boys-roster (2026-07-05) — same shape as mens, backed by
        // roster_columns / roster_assignments filtered to domain='boys'.
        // Pulls registrants from both Boys Club and Girls Club LA programs.
        router_.useController("/api/boys-roster", boys_roster_controller_);
        // Women's roster — same shape as mens (single LA program), backed by
        // `teams` filtered to gender_category='womens' (migration 250).
        router_.useController("/api/womens-roster", womens_roster_controller_);
        // Phase 9 — person-billing (POST upsert + /mark-billed) ported to C++.
        router_.useController("/api/person-billing", person_billing_controller_);

        // 2026-07-06 — PAY-reminder click logger (records SMS/Email button
        // clicks fired from the Mens/Boys roster PAY buttons so the coach
        // can see "last contact + method" on the card).
        router_.useController("/api/pay-reminder-log", pay_reminder_log_controller_);
        // Roster-card WELCOME button (owner 2026-09-06): magic link + person_welcomes row.
        router_.useController("/api/welcomes", welcome_controller_);
        // 💵 band Prorate box (mig 1603): new members billed only the $1 fee.
        router_.useController("/api/prorates", prorate_controller_);
        // 🆕 band onboarding report + #onboarding 🆕 New members (mig 1896).
        router_.useController("/api/new-members", new_member_controller_);
        // #rsvps board (owner 2026-09-17): RSVP standing per player + tracked reminders.
        router_.useController("/api/rsvp-board", rsvp_board_controller_);
        // Health dropdown on the #teams cards (owner 2026-10-02, mig 510): injuries excuse RSVPs + fines.
        router_.useController("/api/person-health", person_health_controller_);
        router_.useController("/api/person-teams", person_teams_controller_);
        // ⋯ player sheet: the same card from every screen (owner 11/20).
        router_.useController("/api/person-sheet", person_sheet_controller_);
        router_.useController("/api/person-todos", person_todo_controller_);
        router_.useController("/api/flyer-email", flyer_email_controller_);   // ✉️ #flyers (mig 5133)
        router_.useController("/api/fh-texts", fh_texts_controller_);         // 📱 #fh-texts (mig 5143)
        router_.useController("/api/person-sees", person_sees_controller_);  // 👁 SEES + 📋 ROSTERS (mig 1435)
        router_.useController("/api/practice-criteria", practice_criteria_controller_);
        // #jobs (mig 625): auto-assigned event jobs, sticky homes, default-done check-off.
        router_.useController("/api/jobs", jobs_controller_);
        // #coach-schedule (mig 955): the days each coach covers.
        router_.useController("/api/coach-schedule", coach_schedule_controller_);
        // #awards (mig 800): All-Stars to the league director + club awards per team, per season.
        router_.useController("/api/awards", awards_controller_);
        // #fundraising (mig 5413): fundraising projects, each with to-dos + money in/out.
        router_.useController("/api/fundraising", fundraising_controller_);
        // #kit board (owner 2026-09-18): uniform numbers + kit handed out (mig 373).
        router_.useController("/api/kit-board", kit_board_controller_);
        router_.useController("/api/field-plan", field_plan_controller_);
        router_.useController("/api/formation-tactics", formation_tactics_controller_);
        router_.useController("/api/tactic-plans", tactic_plans_controller_);
        // FH Texter (mig 667): a coach's own phone sends what they click Send on.
        router_.useController("/api/phone-relay", phone_relay_controller_);
        // 📰 FH Assistant fetches Newspapers.com pages (mig 5385).
        router_.useController("/api/paper-pages", paper_pages_controller_);
        router_.useController("/api/game", game_roster_controller_);
        // #security (owner 2026-09-24): nightly gate photo check-in + upload link (mig 421/424).
        router_.useController("/api/security", lockup_controller_);
        router_.useController("/api/attendance-calls", attendance_call_controller_);
        router_.useController("/api/roster-watch", roster_watch_controller_);
        // #logos (owner 2026-09-25): club crests stored in the DB, opponent text -> club (mig 428).
        router_.useController("/api/club-logos", club_logo_controller_);
        router_.useController("/api/files", club_file_controller_);
        router_.useController("/api/invoices", invoice_controller_);
        // #finances (mig 490): summary, revenue and expense projections.
        router_.useController("/api/finances", finances_controller_);
        // #fines (mig 534): the Men's fines by month and player.
        router_.useController("/api/fines", fines_controller_);
        // 🙋 volunteer shifts (mig 1222): approve / decline a player's pick.
        router_.useController("/api/volunteer", volunteer_controller_);
        router_.useController("/api/coaching-books", coaching_books_controller_);   // 📚 owner only
        router_.useController("/api/rules", rules_controller_);   // 📋 club → section → team rules
        router_.useController("/api/film-analysis", film_analysis_controller_);     // 🎥 film tracking, mig 1993
        router_.useController("/api/exercises", exercises_controller_);     // 🏋️ exercise catalog, mig 2191
        router_.useController("/api/session-plans", session_plans_controller_);     // 🗓 practice + warm-up plans, mig 5020
        router_.useController("/api/proposals", proposals_controller_);   // 📑 #proposals (mig 1572)
        router_.useController("/api/onboarding", onboarding_controller_);
        router_.useController("/api/league-entries", league_entry_controller_);   // 📝 mig 1746
        router_.useController("/api/study", study_controller_);   // 🎓 own study plans (mig 1937)
        // #film (mig 599): the league's game-film sheet, read-only, fuzzily
        // matched to games.
        router_.useController("/api/film", film_controller_);
        // #apsl (mig 819): the APSL pyramid — conferences, Tier 2 affiliates, live tables, totals.
        router_.useController("/api/pyramid", pyramid_controller_);
        // ⛅ Weather (mig 1837): the forecast per facility and per event.
        router_.useController("/api/weather", weather_controller_);
        // 🎟 Tickets (mig 1886): gate, ticket page, LA ticket orders.
        router_.useController("/api/tickets", tickets_controller_);
        router_.useController("/api/schedule-links", schedule_links_controller_);
        // #cup-rosters (mig 556): the USASA / EPSA player pool sheet from the men's rosters.
        router_.useController("/api/cup-rosters", cup_roster_controller_);
        // League roster sheet per game + coaches with roster status (mig 560/561).
        router_.useController("/api/roster-sheet", roster_sheet_controller_);
        // #texts (mig 537): who has opted in to club texts, nudge the rest.
        router_.useController("/api/texts-board", sms_opt_in_board_controller_);
        // #contacts (mig 541): the club's people into the operator's phone as a vCard.
        router_.useController("/api/contacts", contacts_controller_);
        // Lineup drafts next to the official lineup (mig 495).
        router_.useController("/api/lineup-drafts", lineup_draft_controller_);
        // Email drafts to one contact — the league commissioner first (mig 724).
        router_.useController("/api/contact-drafts", contact_drafts_controller_);
        // The league's own roster sheet, pulled fresh per game (mig 501).
        router_.useController("/api/official-roster", official_roster_controller_);
        // Who a message about one game reaches — the bulk ✉/💬 buttons on #game-center (mig 506).
        router_.useController("/api/game-message", game_message_controller_);
        router_.useController("/api/carpool", carpool_controller_);
        // 🎯 Match plan on #game-center: match-day timeline, set pieces, tactics (mig 966).
        router_.useController("/api/match-plan", match_plan_controller_);
        router_.useController("/api/tactical-live", tactical_live_controller_);
        router_.useController("/api/opponents", opponents_controller_);
        // Schedule release window (migration 334): when next week posts,
        // early opens, standing rule. See ScheduleReleaseController.h.
        router_.useController("/api/schedule", schedule_release_controller_);
        // Payments audit surface (Mens / Boys / Girls tabs on the
        // dedicated payments screen).
        router_.useController("/api/payments", payments_controller_);
        // Operator "run this card in LA" work queue (companion to the
        // payments Members view).  LA's payments API is read-only, so
        // this is a flag-and-track table + a queue UI.
        router_.useController("/api/charge-flags", charge_flags_controller_);
        // Phase 10 — admin glue.  POST /api/admin/leagueapps-link/backfill
        // (operator-driven persons sweep).
        router_.useController("/api/admin", admin_la_backfill_controller_);
        // Phase 11 — /api/leads* (Meta Lead-Ads triage surface).
        router_.useController("/api/leads", leads_controller_);
        // Phase 12 — /api/ads* (Meta Ads Marketing API surface).
        router_.useController("/api/ads", ads_controller_);
        // Phase 14 — /webhook/meta-leads (Meta lead-ads webhook receiver).
        // Replaces the deleted meta-leads-webhook Node service.
        router_.useController("/webhook", leads_webhook_controller_);
        // Phase 13 — /api/stream (long-lived SSE channel for /dashboard#lineups).
        // The LineupNotificationHub background thread (started in initialize())
        // owns the LISTEN fh_lineups socket and fans NOTIFY payloads out.
        router_.useController("/api", stream_controller_);
        router_.useController("/api/eligibility", eligibility_controller_);
        router_.useController("/api/social", social_controller_);
        router_.useController("/api/public", public_controller_);
        // footballhome.org/<slug> club / league pages (mig 632).
        router_.useController("/api/orgs", organization_controller_);
        // Recurring event series admin surface (GET/POST/PUT/DELETE
        // CRUD).  The Sunday-8pm materialisation cron was retired
        // 2026-07-17 when RSVPs moved onto the gcal-driven
        // fh_events surface.
        router_.useController("/api/match-series", match_series_controller_);
        // Signed-in-player self-service surface: men's chat only.
        // RSVPs live on /api/calendar/* (fh_event_rsvps).
        router_.useController("/api/my", my_controller_);
        // Web Push opt-in: GET /api/push/vapid-public-key (public) +
        // POST/DELETE /api/my/push-subscriptions (session required).
        router_.useController("/api/my", push_controller_);
        router_.useController("/api/messages/templates", message_template_controller_);
        router_.useController("/api/menu", menu_controller_);   // main menu groups + pages (mig 1244)

        // Google Calendar mirror read surface (Slice 4, see
        // docs/calendar-design.md). Reads from fh_events joined to
        // gcal_events populated by scripts/gcal-sync.js +
        // scripts/gcal-classify.js on the 5-min systemd timer.
        //   GET /api/calendar/upcoming?days=<int>
        router_.useController("/api", calendar_controller_);
        // Attendance / RSVP report (#reports) — see ReportsController.h.
        router_.useController("/api/reports", reports_controller_);

        // Slice 12 — fh-sim lobby + JWT bridge.
        //   GET  /api/sim/matches
        //   POST /api/sim/matches
        //   POST /api/sim/matches/:matchId/join   (mints sim-side HS256 JWT)
        router_.useController("/api/sim", sim_lobby_controller_);

        // Slice 13 sub-slice 8 — fh-sim debug endpoints (admin-only,
        // gated on FH_ENABLE_SIM_DEBUG=1). Uses migration 201 decode
        // helpers for input/event visibility; /state defers to
        // sub-slice 8.1 (cross-container fh-sim-replay spawn).
        //   GET  /api/sim/debug/matches/:id/inputs
        //   GET  /api/sim/debug/matches/:id/events
        //   GET  /api/sim/debug/matches/:id/state    (501 today)
        router_.useController("/api/sim/debug", sim_debug_controller_);

        // Tactical Games — Learning Game 1 (Trail Test).  Pure client-
        // side canvas game; this controller is just the storage seam.
        //   POST /api/tactical/trail-test/results   (complete A+B session)
        //   POST /api/tactical/trail-test/attempts  (telemetry, incl. drop-outs)
        //   GET  /api/tactical/trail-test/results   (caller's history)
        router_.useController("/api/tactical", trail_test_controller_);

        // 🔄 Background LA sync (owner 12/01): a page whose data came from the
        // kept LeagueApps result asks here whether the refresh behind it
        // landed — 🟢 synced / 🔴 failed or still running after 30 s
        // (frontend lib/la-sync.js, core/Controller.cpp LaCache).
        router_.get("/api/la-sync/wait", [](const Request& request) {
            return Response::json(Controller::laSyncWaitJson(request.getQueryParam("t"), 30));
        });
        router_.get("/api/sync/health", [](const Request& request) {
            return Response::json(BackgroundSync::healthJson(request.getQueryParam("screen")));
        });
        router_.get("/api/sync/wait", [](const Request& request) {
            return Response::json(BackgroundSync::waitJson(request.getQueryParam("t"), 30));
        });

        // Add basic health check endpoint
        router_.get("/health", [](const Request& request) {
            return Response::json("{\"status\":\"healthy\",\"service\":\"footballhome-backend\"}");
        });
        
        // Add root endpoint
        router_.get("/", [](const Request& request) {
            return Response::json("{\"message\":\"Football Home API Server\",\"version\":\"1.0\"}");
        });
        
        std::cout << "✅ Routes configured successfully" << std::endl;
    }
    
    bool createSocket() {
        // Create socket
        server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd_ < 0) {
            std::cerr << "❌ Socket creation failed" << std::endl;
            return false;
        }
        
        // Set socket options
        int opt = 1;
        if (setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
            std::cerr << "❌ setsockopt failed" << std::endl;
            return false;
        }
        
        // Bind socket
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(port_);
        
        if (bind(server_fd_, (struct sockaddr*)&address, sizeof(address)) < 0) {
            std::cerr << "❌ Bind failed on port " << port_ << std::endl;
            return false;
        }
        
        // Listen. Backlog capped at SOMAXCONN (128 on modern Linux) so
        // a spawn-burst of 20+ concurrent clients doesn't see connections
        // dropped at the kernel level while accept() catches up. The old
        // value of 10 was fine for interactive traffic but the Slice 14.7
        // orchestrator load test showed the kernel silently ECONNREFUSING
        // requests past 10 in-flight — visible in the test as "curl (7)
        // Failed to connect" for the tail of a burst.
        if (listen(server_fd_, SOMAXCONN) < 0) {
            std::cerr << "❌ Listen failed" << std::endl;
            return false;
        }
        
        return true;
    }
    
    void handleClient() {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        
        int client_fd = accept(server_fd_, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) {
            std::cerr << "❌ Accept failed" << std::endl;
            return;
        }
        
        // Handle request in separate thread for better concurrency.
        // The lambda MUST NOT let any exception escape — an unhandled
        // exception in a detached std::thread calls std::terminate and
        // takes the whole backend process down. processRequest() itself
        // has a top-level catch(std::exception&), but a non-std throw
        // (e.g. an ABI-level bad_cast) would slip past it. Belt-and-
        // braces catch(...) here guarantees no request-processing path
        // can crash the server. Discovered via the Slice 14.7 20-way
        // concurrent load test, which caused a compose auto-restart.
        std::thread([this, client_fd]() {
            try {
                this->processRequest(client_fd);
            } catch (const std::exception& e) {
                std::cerr << "❌ Uncaught std::exception in request thread: "
                          << e.what() << std::endl;
                ::close(client_fd);
            } catch (...) {
                std::cerr << "❌ Uncaught non-std exception in request thread"
                          << std::endl;
                ::close(client_fd);
            }
        }).detach();
    }
    
    void processRequest(int client_fd) {
        try {
            // Read request with support for large bodies (up to 10MB)
            static const size_t MAX_BODY_SIZE = 200 * 1024 * 1024;
            static const size_t CHUNK_SIZE = 65536;

            // Read initial chunk (headers + start of body)
            char initial_buf[CHUNK_SIZE];
            ssize_t bytes_read = read(client_fd, initial_buf, sizeof(initial_buf));

            if (bytes_read <= 0) {
                close(client_fd);
                return;
            }

            std::string raw_request(initial_buf, bytes_read);

            // Find end of headers to determine Content-Length
            size_t header_end = raw_request.find("\r\n\r\n");
            if (header_end != std::string::npos) {
                size_t body_start = header_end + 4;
                size_t body_received = raw_request.size() - body_start;

                // Parse Content-Length from headers
                size_t content_length = 0;
                std::string headers_section = raw_request.substr(0, header_end);
                size_t cl_pos = headers_section.find("Content-Length:");
                if (cl_pos == std::string::npos)
                    cl_pos = headers_section.find("content-length:");
                if (cl_pos != std::string::npos) {
                    size_t val_start = cl_pos + 15; // length of "Content-Length:"
                    while (val_start < headers_section.size() && headers_section[val_start] == ' ')
                        val_start++;
                    size_t val_end = headers_section.find("\r\n", val_start);
                    if (val_end == std::string::npos) val_end = headers_section.size();
                    content_length = std::stoull(headers_section.substr(val_start, val_end - val_start));
                }

                // Read remaining body if needed (cap at MAX_BODY_SIZE)
                if (content_length > MAX_BODY_SIZE) content_length = MAX_BODY_SIZE;
                if (content_length > 0 && body_received < content_length) {
                    size_t remaining = content_length - body_received;
                    raw_request.reserve(body_start + content_length);
                    char chunk[CHUNK_SIZE];
                    while (remaining > 0) {
                        size_t to_read = std::min(remaining, sizeof(chunk));
                        ssize_t n = read(client_fd, chunk, to_read);
                        if (n <= 0) break;
                        raw_request.append(chunk, n);
                        remaining -= n;
                    }
                }
            }
            
            // Parse request and route
            Request request(raw_request);
            std::cout << "📨 " << request.toString() << std::endl;
            
            // 🎭 View-as: the request runs as the viewed person (reads only).
            auto viewAsDenied = ViewAs::apply(request);
            BackgroundSync::beginRequest();
            Response response = viewAsDenied ? *viewAsDenied : router_.handle(request);
            // 🟢🟡🔴 the outside syncs this answer kicked (core/BackgroundSync.h).
            if (std::string xs = BackgroundSync::takeHeader(); !xs.empty()) response.setHeader("X-Sync", xs);

            // Streaming responses (SSE) take ownership of the socket: the
            // handler writes the HTTP preamble itself, registers with the
            // long-lived publisher, and is responsible for the eventual
            // close().  Skip the normal write + close path entirely.
            if (response.isStream()) {
                std::cout << "📤 stream takeover (fd " << client_fd << ")" << std::endl;
                response.streamHandler()(client_fd);
                return;
            }

            // Send response
            std::string http_response = response.toHttpString();
            send(client_fd, http_response.c_str(), http_response.length(), MSG_NOSIGNAL);
            
            std::cout << "📤 " << response.toString() << std::endl;
            
        } catch (const std::exception& e) {
            std::cerr << "❌ Request processing error: " << e.what() << std::endl;
            
            // Send error response
            Response error_response = Response::internalError("Internal server error");
            std::string http_response = error_response.toHttpString();
            send(client_fd, http_response.c_str(), http_response.length(), MSG_NOSIGNAL);
        } catch (...) {
            // Non-std::exception throws (rare, but possible from ABI
            // internals or legacy code) would otherwise propagate up
            // to the thread lambda's outer catch(...). Handle here so
            // the client at least sees a 500 instead of a dead socket.
            std::cerr << "❌ Request processing error: non-std exception"
                      << std::endl;
            Response error_response = Response::internalError("Internal server error");
            std::string http_response = error_response.toHttpString();
            send(client_fd, http_response.c_str(), http_response.length(), MSG_NOSIGNAL);
        }
        
        close(client_fd);
    }
};

int main(int argc, char** argv) {
    // Initialize libcurl globally before any threads are created
    curl_global_init(CURL_GLOBAL_ALL);

    try {
        int port = 3001;
        if (argc > 1) {
            try {
                port = std::stoi(argv[1]);
            } catch (const std::exception&) {
                std::cerr << "⚠️ Invalid port argument: " << argv[1] << std::endl;
            }
        }

        HttpServer server(port);
        
        if (!server.initialize()) {
            std::cerr << "❌ Server initialization failed" << std::endl;
            curl_global_cleanup();
            return 1;
        }
        
        server.run();
        
    } catch (const std::exception& e) {
        std::cerr << "❌ Server error: " << e.what() << std::endl;
        curl_global_cleanup();
        return 1;
    }
    
    curl_global_cleanup();
    return 0;
}