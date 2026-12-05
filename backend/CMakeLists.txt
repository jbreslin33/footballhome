cmake_minimum_required(VERSION 3.16)
project(footballhome_backend)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find required packages
find_package(PkgConfig REQUIRED)
pkg_check_modules(PQXX REQUIRED libpqxx)

# Include directories
include_directories(src)
# shared/ (repo root): code the backend and the game engine both build —
# shared/tactics/TacticGeometry.hpp.  The builder mounts it at /shared
# (/src/../shared) and the full build copies it there (Dockerfile
# COPY --from=shared), so ../shared resolves in both.
include_directories(${CMAKE_SOURCE_DIR}/../shared)
include_directories(${PQXX_INCLUDE_DIRS})

# Source files
set(SOURCES
    src/main.cpp
    src/core/Request.cpp
    src/core/Response.cpp
    src/core/Router.cpp
    src/core/Controller.cpp
    src/core/BackgroundSync.cpp
    src/core/HttpClient.cpp
    src/core/JwtRS256.cpp
    src/core/Crypto.cpp
    src/core/ViewAs.cpp
    src/core/Mail.cpp
    src/core/TeamLabel.cpp
    src/database/Database.cpp
    src/database/Model.cpp
    src/database/SqlFileLogger.cpp
    src/database/SqlBuilder.cpp
    src/models/User.cpp
    src/models/Team.cpp
    src/models/TeamCoach.cpp
    src/models/TeamRoster.cpp
    src/models/PersonLinker.cpp
    src/models/TeamReconciliation.cpp
    src/models/PersonOverride.cpp
    src/models/PersonMerge.cpp
    src/models/PaymentsOverview.cpp
    src/models/EventAccess.cpp
    src/models/NoticeBoard.cpp
    src/models/Expenses.cpp
    src/models/ProgramBudget.cpp
    src/models/CoachingPlan.cpp
    src/models/PyramidForecast.cpp
    src/models/DuesLedger.cpp
    src/models/CashFlow.cpp
    src/models/LaPool.cpp
    src/models/PersonBilling.cpp
    src/models/DuesPolicy.cpp
    src/models/PayReminderLog.cpp
    src/models/ContactDrafts.cpp
    src/models/PersonActivity.cpp
    src/models/PersonFines.cpp
    src/models/WelcomeLog.cpp
    src/models/ProrateLog.cpp
    src/models/NewMemberOnboarding.cpp
    src/models/WelcomeMessage.cpp
    src/models/MessageCopy.cpp
    src/models/RsvpBoard.cpp
    src/models/PersonHealth.cpp
    src/models/PersonTeams.cpp
    src/models/PersonSheet.cpp
    src/models/StarterCriteria.cpp
    src/models/KitBoard.cpp
    src/models/FieldPlan.cpp
    src/models/FormationTactics.cpp
    src/models/TacticPlans.cpp
    src/models/TaxonomySync.cpp
    src/models/GameRoster.cpp
    src/models/SmsOptInBoard.cpp
    src/models/Contacts.cpp
    src/models/FacilityLockup.cpp
    src/models/LogoImage.cpp
    src/models/ClubLogo.cpp
    src/models/ClubFile.cpp
    src/models/Invoice.cpp
    src/models/LeagueLogo.cpp
    src/models/Organization.cpp
    src/models/Club.cpp
    src/models/ClubLogoSearch.cpp
    src/models/PersonPayments.cpp
    src/models/ChargeFlags.cpp
    src/models/YouthAgeGroups.cpp
    src/models/YouthRoster.cpp
    src/models/MensTeamColumns.cpp
    src/models/MensTeamAssignments.cpp
    src/models/ActiveTeamBadges.cpp
    src/models/PickupMembership.cpp
    src/models/PersonNameOverrides.cpp
    src/models/MensRoster.cpp
    src/models/RosterBoardExtras.cpp
    src/models/BoysRoster.cpp
    src/models/WomensRoster.cpp
    src/models/Lead.cpp
    src/models/LeadContact.cpp
    src/models/LeadForm.cpp
    src/models/SimRunningMatch.cpp
    src/services/UserService.cpp
    src/services/IdentityService.cpp
    src/services/LeagueAppsService.cpp
    src/services/LaProgramSync.cpp
    src/services/FilmSync.cpp
    src/services/LeagueFormSync.cpp
    src/services/LeagueTableReaders.cpp
    src/services/PyramidSync.cpp
    src/services/WeatherSync.cpp
    src/services/TicketOrderSync.cpp
    src/services/LeagueFixtureSync.cpp
    src/services/TeamPassRoster.cpp
    src/services/GoogleSheetRoster.cpp
    src/services/RosterWatchSync.cpp
    src/services/LaSyncScheduler.cpp
    src/services/LockupScheduler.cpp
    src/services/AttendanceCallScheduler.cpp
    src/services/TodoCallScheduler.cpp
    src/services/SyncAlertScheduler.cpp
    src/services/TwilioService.cpp
    src/services/SessionService.cpp
    src/services/MagicLinkService.cpp
    src/services/MetaLeadsService.cpp
    src/services/MetaAdsService.cpp
    src/services/VisionOcrService.cpp
    src/services/TextBotService.cpp
    src/services/GroupMeService.cpp
    src/services/LineupNotificationHub.cpp
    src/services/WebPushService.cpp
    src/controllers/AuthController.cpp
    src/controllers/MagicLinkAuthController.cpp
    src/controllers/EventRsvpController.cpp
    src/controllers/TeamReconciliationController.cpp
    src/controllers/OAuthController.cpp
    src/controllers/TeamController.cpp
    src/controllers/TeamCoachController.cpp
    src/controllers/TeamRosterController.cpp
    src/controllers/PersonOverrideController.cpp
    src/controllers/PersonMergeController.cpp
    src/controllers/PersonProfileController.cpp
    src/controllers/EventController.cpp
    src/controllers/DivisionController.cpp
    src/controllers/AvailabilityController.cpp
    src/controllers/SystemAdminController.cpp
    src/controllers/TacticalBoardController.cpp
    src/controllers/StatsController.cpp
    src/controllers/ReportsController.cpp
    src/controllers/ClubController.cpp
    src/controllers/ClubLaPoolController.cpp
    src/controllers/YouthRosterController.cpp
    src/controllers/MensRosterController.cpp
    src/controllers/BoysRosterController.cpp
    src/controllers/WomensRosterController.cpp
    src/controllers/PersonBillingController.cpp
    src/controllers/PayReminderLogController.cpp
    src/controllers/WelcomeController.cpp
    src/controllers/ProrateController.cpp
    src/controllers/NewMemberController.cpp
    src/controllers/RsvpBoardController.cpp
    src/controllers/PersonHealthController.cpp
    src/controllers/PersonSeesController.cpp
    src/controllers/PersonTeamsController.cpp
    src/controllers/PersonSheetController.cpp
    src/controllers/PersonTodoController.cpp
    src/controllers/FlyerEmailController.cpp
    src/controllers/FhTextsController.cpp
    src/controllers/PracticeCriteriaController.cpp
    src/controllers/JobsController.cpp
    src/controllers/CoachScheduleController.cpp
    src/controllers/AwardsController.cpp
    src/controllers/FundraisingController.cpp
    src/controllers/KitBoardController.cpp
    src/controllers/FieldPlanController.cpp
    src/controllers/FormationTacticsController.cpp
    src/controllers/TacticPlansController.cpp
    src/controllers/PhoneRelayController.cpp
    src/controllers/GameRosterController.cpp
    src/controllers/LockupController.cpp
    src/controllers/AttendanceCallController.cpp
    src/controllers/RosterWatchController.cpp
    src/controllers/ClubLogoController.cpp
    src/controllers/ClubFileController.cpp
    src/controllers/InvoiceController.cpp
    src/controllers/FinancesController.cpp
    src/controllers/FilmController.cpp
    src/controllers/PyramidController.cpp
    src/controllers/WeatherController.cpp
    src/controllers/TicketsController.cpp
    src/controllers/CarpoolController.cpp
    src/controllers/MatchPlanController.cpp
    src/controllers/TacticalLiveController.cpp
    src/services/CarpoolRouting.cpp
    src/controllers/FinesController.cpp
    src/controllers/VolunteerController.cpp
    src/controllers/CoachingBooksController.cpp
    src/controllers/RulesController.cpp
    src/controllers/FilmAnalysisController.cpp
    src/controllers/ExercisesController.cpp
    src/controllers/SessionPlansController.cpp
    src/controllers/ProposalsController.cpp
    src/controllers/OnboardingController.cpp
    src/controllers/LeagueEntryController.cpp
    src/controllers/StudyController.cpp
    src/models/Study.cpp
    src/models/LeagueEntry.cpp
    src/models/VolunteerShifts.cpp
    src/models/CoachingBooks.cpp
    src/models/ClubRules.cpp
    src/models/FilmAnalysis.cpp
    src/models/Exercises.cpp
    src/models/SessionPlans.cpp
    src/models/Proposals.cpp
    src/models/Tickets.cpp
    src/models/Onboarding.cpp
    src/models/PersonTodos.cpp
    src/controllers/ScheduleLinksController.cpp
    src/controllers/CupRosterController.cpp
    src/controllers/RosterSheetController.cpp
    src/controllers/SmsOptInBoardController.cpp
    src/controllers/ContactsController.cpp
    src/controllers/PaperPagesController.cpp
    src/controllers/LineupDraftController.cpp
    src/controllers/ContactDraftsController.cpp
    src/controllers/OfficialRosterController.cpp
    src/controllers/GameMessageController.cpp
    src/controllers/OpponentsController.cpp
    src/services/ClubLogoFinder.cpp
    src/services/ClubLogoSearchScheduler.cpp
    src/controllers/PaymentsController.cpp
    src/controllers/ChargeFlagsController.cpp
    src/controllers/AdminLaBackfillController.cpp
    src/controllers/LeadsController.cpp
    src/controllers/LeadsWebhookController.cpp
    src/controllers/AdsController.cpp
    src/controllers/StreamController.cpp
    src/controllers/EligibilityController.cpp
    src/controllers/SocialController.cpp
    src/controllers/PublicController.cpp
    src/controllers/OrganizationController.cpp
    src/controllers/MatchSeriesController.cpp
    src/controllers/MyController.cpp
    src/controllers/PushController.cpp
    src/controllers/MessageTemplateController.cpp
    src/controllers/MenuController.cpp
    src/controllers/CalendarController.cpp
    src/controllers/SimLobbyController.cpp
    src/controllers/SimDebugController.cpp
    src/controllers/TrailTestController.cpp
    src/controllers/ScheduleReleaseController.cpp
    src/orchestration/SimOrchestrator.cpp
    src/orchestration/SimPool.cpp
    src/orchestration/SimReaper.cpp)

# Create executable
add_executable(server ${SOURCES})

# Link libraries
target_link_libraries(server 
    ${PQXX_LIBRARIES}
    pthread
    curl
    ssl
    crypto
)

# Compiler flags
target_compile_options(server PRIVATE ${PQXX_CFLAGS_OTHER})

# Set output directory
set_target_properties(server PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)

# Debug information
set(CMAKE_BUILD_TYPE Release)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_definitions(server PRIVATE DEBUG=1)
endif()