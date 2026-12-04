// game/src/persistence/FormationStore.hpp
//
// Loads AI formation shapes from the CLUB's own `formations` table — the
// same rows the lineup picker and tactical boards use (open system,
// DESIGN.md §2: adding a formation on the club page makes it a playable
// AI shape, no engine change). Postgres parses positions_json server-side
// (jsonb_array_elements), so no JSON code enters the daemon.
//
// Coordinate mapping (club → game):
//   club y: 0 = own goal line … 100 = attacking goal line
//     → base.x normalized [-1, 0] kickoff shape: base_x = (y - 100) / 100
//   club x: 0 … 100 across the width (50 = centre)
//     → base.y normalized [-1, +1]: base_y = (x - 50) / 50
//   keeper = label "GK".
//
// DB access happens ONCE at boot (config load, not gameplay); the sim loop
// never touches the database. On any failure the caller falls back to the
// built-in specs with a loud log — the sandbox must boot even if the DB is
// down.

#pragma once

#include "ai/Formation.hpp"
#include "core/ModelParams.hpp"

#include <map>
#include <optional>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace fh::game::persistence {

struct DbConfig {
    std::string host = "footballhome_db";
    std::string dbname = "footballhome";
    std::string user = "footballhome_user";
    std::string password;  // from POSTGRES_PASSWORD
};

// Pure mapping from one club-formation position row to a normalized base
// (unit-tested without a database).
ai::FormationSpec::Pos mapClubPosition(int club_x, int club_y,
                                       bool is_keeper);

// Load a formation by its club `code` (e.g. "4-4-2"). nullopt on any
// failure (connection, unknown code, malformed rows) — caller falls back.
std::optional<ai::FormationSpec> loadFormation(const DbConfig& cfg,
                                               const std::string& code);

// Admin users.id set (the club's real authz chain: users → admins →
// admin_levels; the JWT's role claim is minted EMPTY, so identity is the
// gate). Boot-time load; empty set on failure = nobody gets the admin
// capability, loudly logged.
std::vector<std::int64_t> loadAdminUserIds(const DbConfig& cfg);

// G4.57: direct-opponent pairs by position number (game_direct_opponents):
// (number, opponent_number) — our 9's are their 4 and 5, and so on.
std::vector<std::pair<int, int>> loadDirectPairs(const DbConfig& cfg);
// The player states' catalogue codes (game_engine_terms kind 'state', engine_name → code, mig 1873):
// what the STATES frame calls each state. Empty when the column is absent.
std::vector<std::pair<std::string, std::string>> loadStateCodes(const DbConfig& cfg);
// A concept's dials (game_concept_dials): model param → its "on" value, milli. Empty when none.
std::vector<std::pair<std::string, std::int64_t>> loadConceptDials(const DbConfig& cfg, int concept_id);   // empty when the table is absent: the engine's built-in pairs

struct DemoPlayer {
    std::string name;
    std::string position;          // game_demo_players.position (the roster's label)
    std::int32_t max_speed_cms = 0;   // his top speed (physics); 0 = the match default
};

// One kit, colours 0xRRGGBB, -1 = the client's default.
struct Kit {
    std::int32_t shirt = -1, shorts = -1, socks = -1, trim = -1;
};

struct DemoTeam {
    std::string name;            // game_demo_teams.name (the TEAMS frame)
    std::string formation_code;  // mig 636: the club formation this team plays; empty = the env's
    // Every kit he can wear: [0] the home kit (game_demo_teams.kit_*, mig 639), then the change
    // kits in their order (game_demo_team_change_kits, mig 1923). Which one a side wears in a
    // match is server/Kits (chooseKits): the two sides are always told apart.
    std::vector<Kit> kits;
    // Law 4.3 (mig 5377): the club's real goalkeeper kits in their order (game_demo_team_keeper_kits);
    // which one the keeper wears is server/Kits (apart from both sides' shirts).
    std::vector<Kit> keeper_kits;
    std::vector<DemoPlayer> players;  // lineup order (1-11 the formation slots), then the bench
};
std::optional<DemoTeam> loadDemoTeam(const DbConfig& cfg, const std::string& team_name);
// Mig 5088 — a team's PLAN against one formation (game_team_plan): per starter (lineup order) his position class,
// its spot (club board %, -1 = the formation's own), and his man's number in their shape (0 = the shared numbers;
// coach = the plan names him itself rather than computing him); the team's line of engagement (m from their goal,
// 0 = none) and how much higher its back line holds than its formation's generic plan.
struct PlanSlot {
    int spot_x = -1, spot_y = -1;
    bool coach = false;               // the plan names his man(s) itself
    std::vector<int> men, triggers, shadows;   // their numbers: his man/men, who receiving sends him, whom his press hides
};
struct TeamPlan {
    std::string plan;
    std::string board;                // the formation the plan is drawn on — its spots only fit a team on that shape
    double engage_m = 0, line_shift_m = 0;
    std::vector<PlanSlot> slots;   // index = lineup order, like DemoTeam::players
};
std::optional<TeamPlan> loadTeamPlan(const DbConfig& cfg, const std::string& team_name, const std::string& against);
// Mig 5093 — ratings feed the game: each man's rating per attribute (game_team_ratings, engine order, bench too;
// unrated = 70, the 2015/16 league-average player the engine is fitted to) and what each attribute moves
// (game_rating_effects: an engine number, per point off 70 — all 0 until a spread is fitted).
struct RatingEffect { std::string attribute, field; std::int64_t per_point_milli = 0, centre_milli = 70000;
                      std::int64_t min_milli = INT64_MIN, max_milli = INT64_MAX; };   // the effect's cap, ×1000 (none = uncapped)   // per point off the league mean (centre), both ×1000 (the sim stays integer)
std::vector<std::map<std::string, int>> loadTeamRatings(const DbConfig& cfg, const std::string& team_name);
// R3 (11/30) — each man's real rating per technique (game_demo_player_techniques, mig 5156), in roster order like
// loadTeamRatings: code → 1-99. Empty = none. And every technique's parent code (game_techniques), for the fallback.
// in_role (mig 5176): role_rating — his percentile within his position group — instead of the league-wide rating
std::vector<std::map<std::string, int>> loadTeamTechniqueRatings(const DbConfig& cfg, const std::string& team_name, bool in_role = false);
std::map<std::string, std::string> loadTechniqueParents(const DbConfig& cfg);
// R3 (11/30): what a technique rating does in the engine — game_technique_effects rows (technique code, effect, per point
// off rating 50, clamp). None = nothing changes.
struct TechniqueEffect { std::string technique, effect; std::int64_t per_point_milli = 0, min_milli = INT64_MIN, max_milli = INT64_MAX; };
std::vector<TechniqueEffect> loadTechniqueEffects(const DbConfig& cfg);
// 11/30: each man's real aerial duels won (mig 5190), ‰, shrunk 20 duels toward 50 % (roster order; -1 = no record)
// 11/30: generalised — each man's real success ‰ on a technique (or several, comma-separated: pooled by attempts), shrunk `shrink` attempts toward `toward_pct` (roster order; -1 = none)
std::vector<int> loadTeamTechniqueSuccess(const DbConfig& cfg, const std::string& team_name, const std::string& code, int toward_pct, int shrink);
inline std::vector<int> loadTeamAerialWon(const DbConfig& cfg, const std::string& team_name) { return loadTeamTechniqueSuccess(cfg, team_name, "def-aerial-duel", 50, 20); }
// Mig 5125 — the pieces each man does NOT hold (game_team_missing_pieces: mastery-0 pieces and those his beliefs
// neglect), as (roster order, concept id). Empty = everyone holds everything (the default; goldens unchanged).
std::vector<std::pair<int, int>> loadMissingPieces(const DbConfig& cfg, const std::string& team_name);
// Mig 5126 — a team's plan-wide numeric vars (its plan class and the classes it extends, the nearest wins; position '',
// any formation): e.g. press_stand_off_x, trap_share. Values ×1000. Empty = none.
std::map<std::string, std::int64_t> loadPlanVars(const DbConfig& cfg, const std::string& team_name);
// Mig 5145 — a club's press profile from its 2015/16 manager spell (game_team_press_profiles): the line of engagement (m)
// and the presser's stand-off × (×1000). Empty = none (the table absent, or the club not fitted).
struct PressProfile { std::int64_t engage_milli, stand_off_milli; };
std::optional<PressProfile> loadPressProfile(const DbConfig& cfg, const std::string& team_name);
// Mig 5132 — a club's mined pieces in the engine's terms (game_team_engine_pieces) and what the engine did with them.
struct EnginePiece { int their_role, zone, lane, moment; bool hold; int our_role; int p_milli; bool less = false; };   // less: mig 5138
std::vector<EnginePiece> loadEnginePieces(const DbConfig& cfg, const std::string& team_name);
struct PieceUsage { int their_role, zone, lane, moment; bool hold; int our_role; std::uint32_t chances, fired, won; bool less = false; };
void addPieceUsage(const DbConfig& cfg, const std::string& team_name, const std::vector<PieceUsage>& rows);
std::vector<RatingEffect> loadRatingEffects(const DbConfig& cfg);
// G5.40 (§8.140): the Laws at restarts, the club's tactic_restarts (mig 1145) —
// code → law_m (metres opponents keep from the ball), the one statement the club app
// and the game share. Empty when the table is absent (the scratch DB): defaults stand.
std::map<std::string, std::int64_t> loadRestartLawsMilli(const DbConfig& cfg);
// G5.35: every game_demo_teams name, A-Z — the page's matchup dropdowns.
std::vector<std::string> loadDemoTeamNames(const DbConfig& cfg);

// Tactics trainer step 1 (mig 1199): each engine behaviour code (ai::kActCodes) and the
// game_concepts row it plays — id, name and title. Empty if the table is not there yet.
struct ActConcept {
    std::string code;
    int concept_id = -1;
    std::string name, title;
};
std::vector<ActConcept> loadActConcepts(const DbConfig& cfg);

// The match officials (G4.88, mig 822): the crew of `level` (the home
// team's band; falls back to semipro), each man's role and own ratings
// (game_official_ratings). Empty = the World's 50-rated crew.
struct CrewMember {
    int role = 0;                       // core::OfficialRole
    std::string name;
    std::map<std::string, int> ratings; // game_ref_attributes code → 0-100
};
std::vector<CrewMember> loadCrew(const DbConfig& cfg, const std::string& level);
// Law 4.3 (mig 5377): the shirts the officials at this level may wear, in their order (game_official_kits);
// server/Kits picks the first apart from all four players' shirts. Empty = none listed.
std::vector<Kit> loadOfficialKits(const DbConfig& cfg, const std::string& level);

// Every number the game's physics and player states read (game_model_params),
// keyed "owner.code.param". Empty on any failure — code defaults, loudly logged.
core::ModelParams loadModelParams(const DbConfig& cfg);

// G4.81b (mig 782): real-football reference values at a level band
// (game_benchmarks × game_benchmark_metrics), for the harness to print
// beside its own numbers. Empty on any failure.
struct Benchmark {
    std::string metric, label, unit, competition, season, source;
    int matches = 0;
    double value = 0;
};
std::vector<Benchmark> loadBenchmarks(const DbConfig& cfg, const std::string& level);

}  // namespace fh::game::persistence
