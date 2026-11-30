#pragma once
#include <string>
#include "../third_party/json.hpp"

// TacticPlans — jobs per ball position (migration 1121), shared by Game
// Center's 🎯 Tactics pill and the game engine.
//
// A plan is our formation vs theirs, a moment (game_moments) and a block
// height.  Its states are "ball with their #N", linked by passes from the
// root (their GK has it).  Each state stores where their eleven stand and
// one job per our outfield position: a tactic_job_kinds row (= a
// game_concepts concept) plus their numbers.  Our spots are not stored —
// both the app and the engine compute them from the jobs.
class TacticPlans {
public:
    // { moments: [{code,title}], blocks: [{code,label,gk_y}],
    //   kinds: [{code,concept_id,concept,concept_title,cue,label,target_a_label,target_b_label,partner_label,dist_m,press_m,multi_a,lane_t}],
    //   stances: [{code,label}], restarts: [{code,label,law,our_max_y}] }
    nlohmann::json lookups();
    // Every plan there is, for the teaching room's picker (teach.html, mig 1799):
    // [{ id, us, them, block, block_label, steps }] — formations by code, in
    // the order a coach meets them (ours, then theirs, then high → low).
    nlohmann::json list();
    // The taxonomy of football as the club holds it (#football-taxonomy, mig 1810):
    // moments → principles → concepts, each concept with how far it reaches —
    // its board job and placement rule (tactic_job_kinds), the engine behaviour
    // that plays it (game_engine_acts) — plus techniques, roles, measures, the
    // Laws, and the engine's own vocabulary (game_engine_terms).  One query.
    nlohmann::json taxonomy();
    // 📜 The owner's verdict on a principle of play (mig 1933): adopt | reject | "" = popularity decides.
    bool setPrincipleVerdict(const std::string& code, const std::string& verdict, const std::string& note);
    // Lines from..to of one engine source file as exported to game_engine_sources
    // (backend TaxonomySync, on every load of the page): { file, from, to, commit, text }.
    nlohmann::json source(const std::string& file, int from, int to);

    // One concept as the database holds it (🗄 on #football-taxonomy, mig 1827): the
    // game_concepts table (columns, key, foreign keys), this row, the rows it points to and
    // every table that points at it with its rows — read from the catalogue, so a new
    // table or column shows without a code change.  Empty when there is no such concept.
    nlohmann::json conceptDb(long long conceptId);
    nlohmann::json playerSheet(long long teamId, long long shirt);   // 🏃 Players sheet: his ratings (game_team_ratings), loaded on open
    nlohmann::json conceptBooks(long long conceptId);   // book patterns tagged with the concept

    // ⭐ Shortcuts (mig 1177): the job kinds on the list atop the dropdown,
    // [code], in the dropdown's order.  lookups() carries it as "shortcuts".
    nlohmann::json shortcuts();

    // Puts a job on the list (on) or takes it away.  False = no such kind.
    bool setShortcut(const std::string& kind, bool on, long long byUserId);

    // The plan for a matchup, or null; with its states (root first, then by
    // id), each { id, parent_state_id, ball_with, restart|null, opponents: [{number,x,y}],
    // jobs: [{position_id,kind,targets:[their numbers],target_b,partner_position_id,stance}] }.  Also our formation's
    // spots (our_positions) and theirs mirrored (opponent_base) for states
    // without stored opponents.
    nlohmann::json find(long long formationId, long long opponentFormationId,
                        const std::string& moment, const std::string& block);

    // Our spots for one state, solved by the shared geometry
    // (shared/tactics/TacticGeometry.hpp — the rules the game engine plays):
    // { ball, players: [{position_id,x,y}], free, doubled }.  find() carries
    // the same as each state's "solved"; this answers a state being edited.
    nlohmann::json solve(long long formationId, const std::string& block, const nlohmann::json& state);

    // Creates the plan with its root state (their GK on the ball, their
    // formation mirrored as the opponents, no jobs).  Returns the plan id;
    // an existing plan's id when it is already there.  0 = bad inputs.
    long long create(long long formationId, long long opponentFormationId,
                     const std::string& moment, const std::string& block, long long byUserId);

    // The state reached by passing from parent to their #ballWith — made by
    // copying the parent's opponents and jobs when new.  0 = no such parent.
    long long addState(long long parentStateId, int ballWith);

    // Replaces a state's opponents and jobs (validated by the controller).
    // False when there is no such state.
    bool putState(long long stateId, const nlohmann::json& body);

    // A frozen game moment copied to the board (mig 1202, trainer step 4):
    // finds or makes the plan (us_team / them_team → game_demo_teams
    // formation, moment, block from the ball's height) and ALWAYS adds a
    // fresh state under its root — never an authored one.  Concepts map to
    // job kinds by concept_id; a man whose concept needs a target the copy
    // doesn't name keeps no job (home).  Returns {plan_id, state_id, us,
    // them, block, jobs, skipped} or {error} (bad team / formation).
    nlohmann::json copyFromGame(const nlohmann::json& body, long long byUserId);

    // Deletes a non-root state and everything after it.  False when there is
    // no such state or it is the root.
    bool deleteState(long long stateId);
};
