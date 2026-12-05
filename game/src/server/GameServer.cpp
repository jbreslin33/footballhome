// game/src/server/GameServer.cpp
//
// G5.23 (DESIGN §8.121): the match daemon, slimmed to what the clean game is —
// claims, human intents, the brain overlay, an admin's roster reload and sim
// speed, the officials, snapshots and events. Gone with the old brain: levels
// and MATCH_SETTINGS, per-player ratings / attributes and their edits, game
// models, demands and params (PRESETS, CONCEPTS, DEMANDS, PARAMS frames),
// phases of play (RUN_PHASE) and the corner / phase shapes.

#include "ai/concepts/TechniqueOf.hpp"
#include "server/GameServer.hpp"

#include <algorithm>
#include <cmath>
#include "server/Kits.hpp"

#include "net/Wire.hpp"

#include <cstdio>

namespace fh::game::server {

using math::Fixed64;
using namespace net;

GameServer::GameServer(Config cfg, INetworkTransport& transport)
    : cfg_{cfg},
      transport_{transport},
      world_{cfg.slot_count, Fixed64::fromInt(cfg.max_speed_mps),
             core::Pitch{cfg.model_params}, cfg.half_length_ticks},   // Law 1 from the DB rows (mig 5370)
      brain_{ai::TeamSetup::splitHalves(cfg.slot_count),
             world_.pitchHalfX(), world_.pitchHalfY(),
             cfg.formation_home, cfg.formation_away} {
    transport_.setOnConnect(
        [this](ClientId id, const auth::JwtClaims& c) { onConnect(id, c); });
    transport_.setOnDisconnect([this](ClientId id) { onDisconnect(id); });
    transport_.setOnMessage(
        [this](ClientId id, std::span<const std::uint8_t> b) {
            onMessage(id, b);
        });
    // Tactics trainer step 1: ai::Act codes → the game_concepts rows they play (mig 1199).
    for (auto& c : act_concept_) c = 255;
    for (const auto& a : cfg_.acts) {
        if (a.concept_id < 0 || a.concept_id > 254) continue;
        for (int i = 1; i < ai::kActCount; ++i)
            if (a.code == ai::kActCodes[i]) act_concept_[i] = static_cast<std::uint8_t>(a.concept_id);
        bool have = false;
        for (const auto& e : concept_legend_.entries) have = have || e.id == a.concept_id;
        if (!have) concept_legend_.entries.push_back({static_cast<std::uint8_t>(a.concept_id), a.name, a.title});
    }

    startMatch();
    if (cfg_.practice) practiceStart();
}

// G5.35: the match from cfg_ — a fresh World and Brain on its formations
// and rosters, everyone on the spawn lines. The constructor and NEW_MATCH.
// Mig 5088 — the teams' PLANS drive their players (owner 11/28: "build it all"), when the club DB says so
// (physics.plan.drive; the harness DB has no row, so its goldens never move): each starter's position class moves
// his formation spot (Klopp's false 9 drops to (50, 60)), a coach's directOpponent becomes that side's matchup
// (concept.direct.t<team>.pair_<our>_<their>), and the plan's line of engagement / defensive line go to the block.
// Loaded at kickoff, between ticks — config, not sim-loop DB access; a failed load plays the team as before.
void GameServer::applyPlans(ai::FormationSpec& home, ai::FormationSpec& away, core::ModelParams& mp) {
    if (cfg_.model_params.fixed("physics.plan.drive", 0).raw <= 0) return;
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;   // the harness reads plans from the club DB, physics from its own
    if (!db) return;
    ai::FormationSpec* spec[2] = {&home, &away};
    const persistence::DemoTeam* team[2] = {&cfg_.roster_home, &cfg_.roster_away};
    for (int t = 0; t < 2; ++t) {
        if (team[t]->name.empty()) continue;
        // the coach-model VS test (11/29): one side's plan off, the other's on — "physics.plan.off_t<team>" = 1
        if (cfg_.model_params.fixed("physics.plan.off_t" + std::to_string(t), 0).raw > 0) {
            std::printf("fh-game: %s plays no plan (physics.plan.off_t%d)\n", team[t]->name.c_str(), t);
            continue;
        }
        const auto plan = persistence::loadTeamPlan(*db, team[t]->name, spec[1 - t]->code);
        if (!plan) continue;
        const bool fits = plan->board.empty() || plan->board == spec[t]->code;   // its spots are drawn on its own board
        int moved = 0, named = 0, trig = 0, hide = 0;
        const std::string k = "plan.t" + std::to_string(t) + ".";
        for (std::size_t i = 0; i < plan->slots.size() && i < spec[t]->positions.size(); ++i) {
            const auto& ps = plan->slots[i];
            auto& pos = spec[t]->positions[i];
            if (fits && ps.spot_x >= 0 && ps.spot_y >= 0) { pos.base = persistence::mapClubPosition(ps.spot_x, ps.spot_y, pos.keeper).base; ++moved; }
            if (pos.number <= 0) continue;
            const std::string n = std::to_string(pos.number) + "_";
            if (ps.coach) for (int m : ps.men) if (m > 0) { mp.setMilli("concept.direct.t" + std::to_string(t) + ".pair_" + n + std::to_string(m), 1000); ++named; }
            for (int m : ps.triggers) if (m > 0) { mp.setMilli(k + "trigger_" + n + std::to_string(m), 1000); ++trig; }
            for (int m : ps.shadows) if (m > 0) { mp.setMilli(k + "shadow_" + n + std::to_string(m), 1000); ++hide; }
        }
        if (cfg_.model_params.fixed("physics.plan.mined", 1000).raw > 0) {   // mig 5132: the club's mined pieces (its 2015/16 manager's patterns) → the block (dpiece.t<team>.*); physics.plan.mined=0 = off (A/B)
            const auto pieces = persistence::loadEnginePieces(*db, team[t]->name);
            const std::string d = "dpiece.t" + std::to_string(t) + ".";
            for (const auto& pc : pieces) {
                const std::string sk = std::to_string(pc.their_role) + "_" + std::to_string(pc.zone) + "_" + std::to_string(pc.lane) + "_" + std::to_string(pc.moment);
                if (pc.hold) mp.setMilli(d + "hold_" + sk, pc.p_milli);
                else if (pc.our_role >= 0) mp.setMilli(d + (pc.less ? "less_" : "go_") + sk + "_" + std::to_string(pc.our_role), pc.p_milli);
            }
            if (!pieces.empty()) std::printf("fh-game: %s plays %zu mined piece(s) of its manager\n", team[t]->name.c_str(), pieces.size());
        }
        {   // mig 5126: the plan's press intensity (Klopp: presser 25 % closer, his own 40 % trap share)
            const auto vars = persistence::loadPlanVars(*db, team[t]->name);
            if (const auto it = vars.find("press_stand_off_x"); it != vars.end()) mp.setMilli(k + "stand_off_x", it->second);
            if (const auto it = vars.find("trap_share"); it != vars.end()) mp.setMilli(k + "double_team", it->second);
        }
        mp.setMilli(k + "engage_m", std::llround(plan->engage_m * 1000));
        mp.setMilli(k + "line_shift_m", std::llround(plan->line_shift_m * 1000));
        // Mig 5145 — the club's press profile (its 2015/16 manager: PPDA → the presser's stand-off ×, share of pressures in
        // their third → the line of engagement) gives the plan's own way. physics.press.profiles = 0 (or no row) = the plan's.
        if (cfg_.model_params.fixed("physics.press.profiles", 0).raw > 0) {
            if (const auto pp = persistence::loadPressProfile(*db, team[t]->name)) {
                mp.setMilli(k + "engage_m", pp->engage_milli);
                mp.setMilli(k + "stand_off_x", pp->stand_off_milli);
                std::printf("fh-game: %s presses to its 2015/16 profile — engages %lld mm out, stand-off x%lld/1000\n",
                            team[t]->name.c_str(), static_cast<long long>(pp->engage_milli), static_cast<long long>(pp->stand_off_milli));
            }
        }
        // 11/30 the per-club press sweep (harness only): "physics.press.force_t<team>_{engage_m,line_shift_m,stand_off_x}"
        // beats the plan, so one side's knob can be measured without writing the club DB.
        for (const char* v : {"engage_m", "line_shift_m", "stand_off_x"}) {
            const std::string fk = "physics.press.force_t" + std::to_string(t) + "_" + v;
            if (cfg_.model_params.has(fk)) mp.setMilli(k + v, cfg_.model_params.milli(fk, 0));
        }
        std::printf("fh-game: %s plays %s vs %s — %d spot(s) moved%s, %d man pick(s), %d trigger(s), %d angle(s), engages %.1f m out, line %+.1f m\n",
                    team[t]->name.c_str(), plan->plan.c_str(), spec[1 - t]->code.c_str(), moved,
                    fits ? "" : (" (plan drawn on " + plan->board + ", team plays " + spec[t]->code + ": spots kept)").c_str(),
                    named, trig, hide, plan->engage_m, plan->line_shift_m);
    }
}

// Mig 5132 — the report back: per club, each mined piece's chances / firings / balls won back in the match just played,
// added to game_piece_engine_usage (the 🛡 Game models page shows them next to the real numbers). Then the counters
// start again with the next brain.
void GameServer::reportPieceUsage() {
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db || !cfg_.report_usage) return;
    for (int t = 0; t < 2; ++t) {
        if (usage_team_[t].empty()) continue;
        std::vector<persistence::PieceUsage> rows;
        for (int k = 0; k < ai::BlockParams::kDpKeys; ++k) {
            const auto ch = brain_.block().dpChances(t, k);
            if (!ch) continue;
            const bool less = k >= ai::BlockParams::kDpLess;   // mig 5138
            const bool hold = !less && k >= ai::BlockParams::kDpSit * 6;
            const int sit = less ? (k - ai::BlockParams::kDpLess) / 6 : hold ? k - ai::BlockParams::kDpSit * 6 : k / 6;
            rows.push_back(persistence::PieceUsage{sit / 12, (sit / 4) % 3, (sit / 2) % 2, sit % 2, hold, hold ? -1 : k % 6,
                                                   ch, brain_.block().dpFired(t, k), brain_.block().dpWon(t, k), less});
        }
        persistence::addPieceUsage(*db, usage_team_[t], rows);
        usage_team_[t].clear();
    }
}

// Mig 5125 — which pieces each man holds (docs/game-brains.md step 4): every piece he does NOT hold becomes
// "pieces.t<team>.slot<k>.missing_<concept>" for the brain. No rows (the default, and the harness's scratch DB) = he
// holds every piece: nothing changes.
void GameServer::applyPieces(core::ModelParams& mp) {
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) return;
    const persistence::DemoTeam* team[2] = {&cfg_.roster_home, &cfg_.roster_away};
    for (int t = 0; t < 2; ++t) {
        if (team[t]->name.empty()) continue;
        const auto missing = persistence::loadMissingPieces(*db, team[t]->name);
        for (const auto& [ord, cid] : missing)
            mp.setMilli("pieces.t" + std::to_string(t) + ".slot" + std::to_string(ord) + ".missing_" + std::to_string(cid), 1000);
        if (!missing.empty()) std::printf("fh-game: %s — %zu piece(s) not held\n", team[t]->name.c_str(), missing.size());
    }
}

// Mig 5093 — ratings feed the game (owner 11/28: "built in right from beginning"): each man's skill and top speed =
// the league-wide fitted numbers (the league-average man) + per_point × (his rating − the league mean) for every
// game_rating_effects row (mig 5096: centred on game_rating_centres). Every
// per_point is 0 until its spread is fitted to the real 2015/16 between-player spread, so today this sets each man
// exactly the league numbers — the pipeline is live, nobody is favoured, goldens stay.
void GameServer::applyRatings(const core::PlayerSkill& league) {
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) return;
    const auto effects = persistence::loadRatingEffects(*db);
    if (effects.empty()) return;
    // physics.rating.scale (×1000; no row = 1): every spread at once — 0 = the league numbers for all (an A/B in the harness)
    const std::int64_t scale_milli = cfg_.model_params.fixed("physics.rating.scale", 1000).raw * 1000 / Fixed64::one().raw;
    const std::uint8_t per_team = cfg_.slot_count / 2;
    int moved = 0;
    for (int t = 0; t < 2; ++t) {
        const persistence::DemoTeam& team = t == 0 ? cfg_.roster_home : cfg_.roster_away;
        if (team.name.empty()) continue;
        const auto ratings = persistence::loadTeamRatings(*db, team.name);
        for (std::uint8_t k = 0; k < per_team && k < ratings.size(); ++k) {
            const auto slot = static_cast<std::uint8_t>(t == 0 ? k : per_team + k);
            core::PlayerSkill s = league;
            std::int64_t speed_cms = k < team.players.size() ? team.players[k].max_speed_cms : 0;
            bool any = false;
            for (const auto& e : effects) {
                if (e.per_point_milli == 0) continue;
                const auto it = ratings[k].find(e.attribute);
                // per point off the league mean (game_rating_centres): the average man plays exactly the fitted numbers
                const std::int64_t r_milli = static_cast<std::int64_t>(it == ratings[k].end() ? 70 : it->second) * 1000;
                std::int64_t dm = e.per_point_milli * (r_milli - e.centre_milli) / 1000 * scale_milli / 1000;   // ×1000
                if (dm < e.min_milli) dm = e.min_milli;   // capped: a rating past the catalogue's spread makes no superhuman
                if (dm > e.max_milli) dm = e.max_milli;
                if (dm == 0) continue;
                any = true;
                const std::int64_t d = (dm >= 0 ? dm + 500 : dm - 500) / 1000;   // rounded to whole units
                const auto add = [&](std::int32_t& f) { f = static_cast<std::int32_t>(f + d); };
                if (e.field == "max_speed_mps") speed_cms += dm / 10;   // m/s ×1000 → cm/s
                else if (e.field == "perception_delay_ticks") add(s.perception_delay_ticks);
                else if (e.field == "kick_angle_err_deg") add(s.kick_angle_err_deg);
                else if (e.field == "kick_power_err_pct") add(s.kick_power_err_pct);
                else if (e.field == "shot_angle_err_deg") add(s.shot_angle_err_deg);
                else if (e.field == "shot_power_err_pct") add(s.shot_power_err_pct);
                else if (e.field == "control_speed_mps") add(s.control_speed_mps);
                else if (e.field == "control_settle_ms") add(s.control_settle_ms);
                else if (e.field == "control_per_mps_ms") add(s.control_per_mps_ms);
                else if (e.field == "intercept_control_pct") add(s.intercept_control_pct);
                else if (e.field == "tackle_success_pct") add(s.tackle_success_pct);
                else if (e.field == "keeper_fumble_pct") add(s.keeper_fumble_pct);
                else if (e.field == "kick_range_m") add(s.kick_range_m);
            }
            if (!any) continue;   // a 70 everywhere (or no spread fitted): the league numbers, as already set
            world_.setSkill(slot, s);
            if (speed_cms > 0) world_.setMaxSpeed(slot, Fixed64::fromFraction(speed_cms, 100));
            ++moved;
        }
    }
    std::printf("fh-game: ratings: %zu effect(s), %d man/men off the league numbers\n", effects.size(), moved);
}

void GameServer::startMatch() {
    reportPieceUsage();   // mig 5132: what the last match did with the mined pieces → the DB (the page shows engine next to real)
    ai::FormationSpec form_home = cfg_.formation_home, form_away = cfg_.formation_away;
    core::ModelParams brain_params = cfg_.model_params;
    applyPlans(form_home, form_away, brain_params);
    usage_team_[0] = cfg_.roster_home.name; usage_team_[1] = cfg_.roster_away.name;   // mig 5132: who to report for
    applyPieces(brain_params);   // mig 5125: the pieces each man does not hold (none = everyone holds everything)
    applyTechniqueEffects(brain_params);   // R3 (11/30): each passer's risk from his technique ratings (no effect rows = ×1)
    world_ = core::World{cfg_.slot_count, Fixed64::fromInt(cfg_.max_speed_mps),
                         core::Pitch{cfg_.model_params}, cfg_.half_length_ticks};   // Law 1 (mig 5370)
    brain_ = ai::Brain{ai::TeamSetup::splitHalves(cfg_.slot_count),
                       world_.pitchHalfX(), world_.pitchHalfY(),
                       form_home, form_away};
    world_.setChangeEnds(cfg_.change_ends);   // Law 8.1 (mig 5381)
    world_.setLocomotion(core::Locomotion(cfg_.model_params));   // G4.51
    world_.setFootsteps(core::Footsteps(cfg_.model_params));     // G5.77
    world_.setBallFlight(core::BallFlight(cfg_.model_params));   // G4.87
    brain_.setModelParams(brain_params);
    recognizer_.reset();
    recognizer_.setFormations(cfg_.formation_home.code, cfg_.formation_away.code);   // the Formation machines (labels)
    recognizer_.configurePerception(cfg_.model_params, cfg_.slot_count);   // mig 5120: every man's perception profile (WHAT HE SEES)
    world_.setMatchSeed(cfg_.match_seed);
    brain_.setMatchSeed(cfg_.match_seed);
    {   // G5.23: every player's skill, league-wide (physics.skill.*)
        core::PlayerSkill k;
        k.configure(cfg_.model_params);
        world_.setSkillAll(k);
        applyRosters();
        applyRatings(k);   // mig 5093: each man's own numbers from his ratings (all spreads 0 today: the league's)
        applyTechniqueRatings();   // R3
        applyAerials();   // 11/30: aerial shares from real duels
        applyTackles();   // 11/30: tackles from real records
        applySaves();     // 11/30: keepers' reach from real save %
    }
    // The officials (G4.88): their own judgement numbers; body and speed the
    // default (6.4 m/s, the old 50-rated official's).
    world_.officials().configure(cfg_.model_params);
    world_.configureAerial(cfg_.model_params);   // G5.3
    world_.configureTempo(cfg_.model_params);    // G5.4
    world_.configureDribble(cfg_.model_params);  // G5.78
    world_.configureKicks(cfg_.model_params);    // G5.79
    world_.configureFouls(cfg_.model_params);    // G5.28
    for (const auto& m : cfg_.crew) {
        auto rating = [&](const char* code) -> std::int16_t {
            const auto it = m.ratings.find(code);
            return it == m.ratings.end() ? std::int16_t{-1} : static_cast<std::int16_t>(it->second);
        };
        core::OfficialRatings r;
        r.pace = rating("pace");
        r.acceleration = rating("acceleration");
        r.positioning = rating("positioning");
        r.offside_judgement = rating("offside_judgement");
        world_.officials().setOfficial(static_cast<core::OfficialRole>(m.role), r, core::Body{},
                                       Fixed64::fromFraction(640, 100));
    }
    // G0 spawn: two facing 11-column lines, home (first half of slots) in
    // the west half, away mirrored east — enough to see and pick every
    // player. Real formation anchoring replaces this in G2 [HELIOS].
    const auto n = cfg_.slot_count;
    const std::uint8_t per_team = n / 2;
    for (std::uint8_t i = 0; i < n; ++i) {
        const bool home = i < per_team;
        const std::uint8_t k = home ? i : i - per_team;
        // y spreads players across the width: -25..+25 m.
        const Fixed64 y = per_team > 1
            ? Fixed64::fromInt(-25) +
                  Fixed64::fromInt(50) * Fixed64::fromFraction(k, per_team - 1)
            : Fixed64::zero();
        const Fixed64 x = Fixed64::fromInt(home ? -15 : 15);
        // Face the opponent goal: home attacks +x, away attacks -x.
        const math::Vec2 face{home ? Fixed64::one() : -Fixed64::one(),
                              Fixed64::zero()};
        world_.placePlayer(i, math::Vec3{x, y, Fixed64::zero()}, face);
        world_.setTeam(i, home ? 0 : 1);
        // Keeper flag from the formation spec (hands + angle play).
        const ai::FormationSpec& spec =
            home ? (cfg_.formation_home.valid(per_team) ? cfg_.formation_home
                                                        : ai::builtinFormation(per_team))
                 : (cfg_.formation_away.valid(per_team) ? cfg_.formation_away
                                                        : ai::builtinFormation(per_team));
        world_.setKeeper(i, spec.positions[k].keeper);
    }
}

void GameServer::applyRosters() {
    const std::uint8_t per_team = cfg_.slot_count / 2;
    slot_names_.assign(cfg_.slot_count, "");
    for (std::uint8_t i = 0; i < cfg_.slot_count; ++i) {
        const bool home = i < per_team;
        const std::uint8_t k = home ? i : i - per_team;
        const persistence::DemoTeam& team = home ? cfg_.roster_home : cfg_.roster_away;
        if (k < team.players.size()) {
            slot_names_[i] = team.players[k].name;
            if (team.players[k].max_speed_cms > 0)
                world_.setMaxSpeed(i, Fixed64::fromFraction(team.players[k].max_speed_cms, 100));
        } else {
            slot_names_[i] = (home ? "Home " : "Away ") + std::to_string(k + 1);
        }
    }
}

void GameServer::broadcastRoster() {
    RosterFrame rf;
    rf.slots.reserve(cfg_.slot_count);
    for (std::uint8_t i = 0; i < cfg_.slot_count; ++i) {
        RosterEntry e;
        e.name = slot_names_[i];
        rf.slots.push_back(std::move(e));
        rf.numbers.push_back(static_cast<std::uint8_t>(brain_.numberOf(i)));   // 1.17
    }
    {   // 2.11: the formation each side plays and each man's place in it (label, role) — slot k of a
        // side is position k of its spec, as setupPlayers places them.
        const std::uint8_t per_team = cfg_.slot_count / 2;
        const ai::FormationSpec* sp[2] = {&cfg_.formation_home, &cfg_.formation_away};
        for (int t = 0; t < 2; ++t) rf.formation[t] = sp[t]->valid(per_team) ? sp[t]->code : std::string{};
        for (std::uint8_t i = 0; i < cfg_.slot_count; ++i) {
            const int t = i < per_team ? 0 : 1;
            const std::uint8_t k = t == 0 ? i : i - per_team;
            const bool ok = sp[t]->valid(per_team);
            rf.labels.push_back(ok ? sp[t]->positions[k].label : std::string{});
            rf.roles.push_back(ok ? sp[t]->positions[k].role : std::string{});
        }
    }
    const Bytes frame = encodeFrame(FrameType::Roster, encodeRoster(rf));
    for (const auto& [cid, _] : clients_) transport_.send(cid, frame);
}

void GameServer::onConnect(ClientId id, const auth::JwtClaims& claims) {
    // Everyone plays + spectates; the club's admin-ish roles also get the
    // admin capability (live match settings). Same role set the club app's
    // role picker treats as admin.
    // Identity gate: the club mints role:"" into JWTs — real authz is the
    // users→admins chain, loaded at boot. The role-claim check remains as
    // a dev-token convenience.
    bool admin = false;
    for (const auto uid : cfg_.admin_user_ids) {
        if (uid == claims.person_id) { admin = true; break; }
    }
    admin = admin ||
        claims.role == "super" || claims.role == "admin" ||
        claims.role == "club" || claims.role == "system";
    admin = admin || cfg_.practice;   // a practice room is its viewer's own (Rooms.hpp)
    if (admin) admins_.emplace(id, true);

    HelloFrame hello;
    hello.match_id = cfg_.match_id;
    hello.tick_rate = static_cast<std::uint8_t>(core::kTickRate);
    hello.capabilities = kCapPlayer | kCapSpectator |
                         (admin ? kCapAdmin : 0);
    hello.slot_count = cfg_.slot_count;
    hello.pitch_half_x = world_.pitchHalfX();   // Law 1 (mig 5370)
    hello.pitch_half_y = world_.pitchHalfY();
    {   const core::Pitch& pc = world_.pitch();   // 2.4: Law 1's markings
        hello.goal_half_width = pc.goalHalfWidth(); hello.goal_height = pc.goalHeight();
        hello.goal_area_depth = pc.goalAreaDepth(); hello.penalty_area_depth = pc.penaltyAreaDepth();
        hello.penalty_mark = pc.penaltyMarkDistance(); hello.penalty_arc_radius = pc.penaltyArcRadius();
        hello.centre_circle_radius = pc.centreCircleRadius(); hello.corner_arc_radius = pc.cornerArcRadius(); }
    hello.ball_diameter = world_.matchBall().diameter();   // 2.5: Law 2's ball
    hello.post_width = world_.pitch().postWidth();          // 2.14: Law 1's goal frame (mig 5382)

    const Bytes frame = encodeFrame(FrameType::Hello, encodeHello(hello));
    transport_.send(id, frame);
    clients_.emplace(id, true);
    // G4.61 (1.10): the sim speed, so a late joiner's clock runs at it.
    transport_.send(id, encodeFrame(FrameType::Speed, encodeSpeed(SpeedFrame{speed_pct_})));
    transport_.send(id, disciplineFrame());   // 2.15 Law 12.4: who is cautioned, who sent off
    if (interval_left_) transport_.send(id, encodeFrame(FrameType::Interval, encodeInterval(static_cast<std::uint16_t>(interval_left_ / core::kTickRate))));
    {  // G4.41 (1.7): the brain overlay's decision names, index = why code.
        NamesFrame lf;
        for (int i = 0; i < ai::kWhyCount; ++i) lf.names.push_back(ai::kWhyNames[i]);
        transport_.send(id, encodeFrame(FrameType::BrainLegend, encodeNames(lf)));
    }
    // 2.2: the trainer's labels — the concepts the BRAIN feed names (mig 1199).
    transport_.send(id, encodeFrame(FrameType::ConceptLegend, encodeConceptLegend(concept_legend_)));
    sendTeams(id);      // G4.30: which teams are playing
    {   // G5.35 (2.1): every team a match can be made of
        TeamListFrame tl;
        tl.names = cfg_.team_names;
        transport_.send(id, encodeFrame(FrameType::TeamList, encodeTeamList(tl)));
    }
    broadcastRoster();  // names + numbers for every client
}

namespace {
TeamsFrame teamsFrame(const persistence::DemoTeam& home, const persistence::DemoTeam& away,
                      const std::vector<persistence::Kit>& officials) {
    TeamsFrame tf;
    tf.home = home.name;
    tf.away = away.name;
    // Mig 639 kits, chosen so the two sides never look alike (server/Kits, mig 1923); Law 4.3 (mig 5377)
    // the keepers apart from both sides and the officials apart from all four.
    const WornKits worn = chooseKits(home.kits, away.kits, home.keeper_kits, away.keeper_kits, officials);
    const auto put = [](std::int32_t* to, const persistence::Kit& k) { to[0] = k.shirt; to[1] = k.shorts; to[2] = k.socks; to[3] = k.trim; };
    put(tf.kit[0], worn.home);
    put(tf.kit[1], worn.away);
    if (worn.home_keeper_index >= 0) put(tf.keeper_kit[0], worn.home_keeper);
    if (worn.away_keeper_index >= 0) put(tf.keeper_kit[1], worn.away_keeper);
    if (worn.officials_index >= 0) put(tf.official_kit, worn.officials);
    return tf;
}
}  // namespace

void GameServer::sendTeams(ClientId id) {
    transport_.send(id, encodeFrame(FrameType::Teams,
                                    encodeTeams(teamsFrame(cfg_.roster_home, cfg_.roster_away, cfg_.official_kits))));
}

void GameServer::broadcastTeams() {
    const Bytes frame = encodeFrame(FrameType::Teams,
                                    encodeTeams(teamsFrame(cfg_.roster_home, cfg_.roster_away, cfg_.official_kits)));
    for (const auto& [cid, _] : clients_) transport_.send(cid, frame);
}

void GameServer::onDisconnect(ClientId id) {
    clients_.erase(id);
    admins_.erase(id);
    brain_watchers_.erase(id);
    // Release every slot the departing client held; those players revert to
    // idle (AI controllers take them over from G2 on).
    for (auto it = slot_owner_.begin(); it != slot_owner_.end();) {
        if (it->second == id) it = slot_owner_.erase(it);
        else ++it;
    }
}

void GameServer::onMessage(ClientId id, std::span<const std::uint8_t> bytes) {
    // One WebSocket message may carry several fh-game frames back to back.
    std::size_t at = 0;
    while (at < bytes.size()) {
        std::size_t consumed = 0;
        auto frame = decodeFrame(bytes.data() + at, bytes.size() - at,
                                 consumed);
        if (!frame) return;  // malformed/truncated tail: drop the rest
        handleFrame(id, *frame);
        at += consumed;
    }
}

void GameServer::handleFrame(ClientId id, const DecodedFrame& frame) {
    switch (frame.type) {
        case FrameType::Claim: {
            const auto c = decodeClaim(frame.payload);
            if (!c || c->slot >= cfg_.slot_count) return;
            if (c->claim) {
                // First claimant wins; re-claim by the same client is a no-op.
                slot_owner_.try_emplace(c->slot, id);
            } else {
                auto it = slot_owner_.find(c->slot);
                if (it != slot_owner_.end() && it->second == id)
                    slot_owner_.erase(it);
            }
            return;
        }
        case FrameType::PlayerIntent: {
            const auto p = decodePlayerIntent(frame.payload);
            if (!p) return;
            // Only the slot's owner may drive it — the frame's slot field
            // is a request, never a fact.
            auto it = slot_owner_.find(p->slot);
            if (it == slot_owner_.end() || it->second != id) return;
            core::MoveIntent intent;
            intent.move = math::Vec2{p->move_x, p->move_y};
            world_.setIntent(p->slot, intent);
            if (p->action != 0) {
                world_.setAction(p->slot,
                                 static_cast<core::Action>(p->action));
            }
            return;
        }
        case FrameType::BrainWatch: {
            // G4.41: anyone may watch the brains — it's a teaching tool.
            const auto bw = decodeBrainWatch(frame.payload);
            if (!bw) return;
            if (bw->on) {
                brain_watchers_[id] = true;
                if (!last_orders_.empty()) sendBrain();
            } else {
                brain_watchers_.erase(id);
            }
            return;
        }
        case FrameType::ReloadRosters: {
            // Admin-only (G4.32): re-read both teams from the club DB —
            // the page saved a lineup / attributes / roles / kit there.
            // Config load between ticks, not sim-loop DB access: a failed
            // load keeps the team as it is. Formations stay (Brain shape).
            if (!admins_.count(id) || !cfg_.db) return;
            for (persistence::DemoTeam* team : {&cfg_.roster_home, &cfg_.roster_away}) {
                if (team->name.empty()) continue;
                if (auto t = persistence::loadDemoTeam(*cfg_.db, team->name)) {
                    t->formation_code = team->formation_code;
                    *team = std::move(*t);
                }
            }
            applyRosters();
            {   // mig 5093: a saved rating moves his numbers on the next reload too
                core::PlayerSkill k;
                k.configure(cfg_.model_params);
                world_.setSkillAll(k);
                applyRatings(k);
                applyTechniqueRatings();   // R3
                applyAerials();   // 11/30: aerial shares from real duels
                applyTackles();   // 11/30: tackles from real records
                applySaves();     // 11/30: keepers' reach from real save %
            }
            broadcastTeams();
            broadcastRoster();
            std::printf("fh-game: rosters reloaded from the club DB\n");
            return;
        }
        case FrameType::NewMatch: {
            // Admin-only (G5.35, 2.1): any two teams, kicked off fresh — each
            // plays its own formation (the PL sides their usual shape). Loaded
            // between ticks; an unknown or repeated name changes nothing.
            if (!admins_.count(id) || !cfg_.db) return;
            const auto nm = decodeTeams(frame.payload);
            if (!nm || nm->home.empty() || nm->away.empty() || nm->home == nm->away) return;
            auto home = persistence::loadDemoTeam(*cfg_.db, nm->home);
            auto away = persistence::loadDemoTeam(*cfg_.db, nm->away);
            if (!home || !away) return;
            for (auto [team, spec] : {std::pair{&*home, &cfg_.formation_home}, std::pair{&*away, &cfg_.formation_away}})
                if (!team->formation_code.empty())
                    if (auto f = persistence::loadFormation(*cfg_.db, team->formation_code)) *spec = std::move(*f);
            cfg_.roster_home = std::move(*home);
            cfg_.roster_away = std::move(*away);
            ++cfg_.match_seed;   // a new match, its own noise
            slot_owner_.clear();
            last_orders_.clear();
            last_events_.clear();
            endInterval();
            startMatch();
            if (cfg_.practice) {   // a new practice match: its goal kick, paused
                practiceStart();
                const Bytes sp = encodeFrame(FrameType::Speed, encodeSpeed(SpeedFrame{speed_pct_}));
                for (const auto& [cid, _] : clients_) transport_.send(cid, sp);
            }
            broadcastTeams();
            broadcastRoster();
            const Bytes snap = buildSnapshotFrame();
            for (const auto& [cid, _] : clients_) transport_.send(cid, snap);
            std::printf("fh-game: new match %s v %s (seed %llu)\n", cfg_.roster_home.name.c_str(),
                        cfg_.roster_away.name.c_str(), static_cast<unsigned long long>(cfg_.match_seed));
            std::fflush(stdout);
            return;
        }
        case FrameType::Step: {
            // Admin (2.2, trainer step 3): from the freeze, play the next pass.
            if (!admins_.count(id)) return;
            const auto st = decodeStep(frame.payload);
            if (!st || step_stage_) return;
            const auto& b = world_.ball();
            const bool dead = world_.restartTeam() != 0xFF || world_.outStage() != 0;
            step_owner_ = b.owner ? static_cast<int>(*b.owner) : -1;
            step_stage_ = (b.owner || dead) ? 1 : 2;
            step_cap_tick_ = world_.tickCount() + 20 * core::kTickRate;   // a step is at most 20 s
            setSpeedPct(st->pct);
            return;
        }
        case FrameType::Interval: {
            // Law 7.2 (2.13): ready for the second half — a human in the match, or an admin, ends the interval.
            bool in_match = admins_.count(id) > 0;
            for (const auto& [slot, owner] : slot_owner_) if (owner == id) in_match = true;
            if (in_match) endInterval();
            return;
        }
        case FrameType::Speed: {
            // Admin-only (G4.61): one match, one clock — everyone watching
            // runs at the speed the coach picks.
            if (!admins_.count(id)) return;
            const auto sp = decodeSpeed(frame.payload);
            if (sp) setSpeedPct(sp->pct);
            return;
        }
        default:
            onOtherFrame(id, frame);   // a child room's own frames; the match ignores the rest (incl. the frames G5.23 retired)
            return;
    }
}

net::Bytes GameServer::buildSnapshotFrame() const {
    SnapshotFrame s;
    s.tick = world_.tickCount();
    s.players.reserve(cfg_.slot_count);
    for (std::uint8_t i = 0; i < cfg_.slot_count; ++i) {
        const core::PlayerState& p = world_.player(i);
        PlayerSnap snap;
        snap.pos_x = p.pos.x;
        snap.pos_y = p.pos.y;
        snap.vel_x = p.vel.x;
        snap.vel_y = p.vel.y;
        // G4.53: the body's facing, apart from its velocity.
        snap.face_x = static_cast<std::int8_t>((p.face.x * Fixed64::fromInt(127)).raw >> Fixed64::FRAC_BITS);
        snap.face_y = static_cast<std::int8_t>((p.face.y * Fixed64::fromInt(127)).raw >> Fixed64::FRAC_BITS);
        // bit0 human-controlled; bit1 keeper (1.4 additive — clients
        // dress keepers in their own kit).
        // bit2 down in a tackle; bit3 dispossessed / off balance (G4.27,
        // so the client can animate slides and stumbles).
        snap.flags = static_cast<std::uint8_t>(
            (slot_owner_.count(i) ? 1 : 0) | (world_.isKeeper(i) ? 2 : 0) |
            (p.recovery_kind == 1 ? 4 : 0) | (p.recovery_kind == 2 ? 8 : 0) |
            (world_.takingThrow(i) ? 16 : 0) |   // bit4 (G5.2): ball in both hands, overhead
            (world_.lastKickFoot(i) ? 32 : 0) |  // bit5 (G5.79): his last kick was off foot 1 (his left)
            ((world_.lastKickKind(i) & 3) << 6)); // bits6-7 (G5.112): his last kick's kind
        {   // 2.3 (G5.77): his feet
            const core::FootState& ft = world_.feet(i);
            snap.feet_down = static_cast<std::uint8_t>((ft.down[0] ? 1 : 0) | (ft.down[1] ? 2 : 0));
            for (int k = 0; k < 2; ++k) {
                snap.foot_x[k] = static_cast<std::int16_t>((ft.plant[k].x * Fixed64::fromInt(100)).raw >> Fixed64::FRAC_BITS);
                snap.foot_y[k] = static_cast<std::int16_t>((ft.plant[k].y * Fixed64::fromInt(100)).raw >> Fixed64::FRAC_BITS);
                snap.foot_prog[k] = ft.prog[k];
            }
        }
        s.players.push_back(snap);
    }
    const core::BallState& b = world_.ball();
    s.ball.pos_x = b.pos.x;
    s.ball.pos_y = b.pos.y;
    s.ball.pos_z = b.pos.z;
    s.ball.owner = b.owner ? *b.owner : 0xFF;
    s.score0 = world_.score(0);
    s.score1 = world_.score(1);
    s.period = world_.period();
    s.clock_ticks = world_.matchClockTicks();
    s.restart_team = world_.restartTeam();
    // 1.16 (G4.93): the officials, and the assistant's flag for
    // kFlagUpTicks after his offside call is whistled.
    const core::Officials& offs = world_.officials();
    for (int i = 0; i < core::kOfficialCount; ++i) {
        const core::OfficialState& o = offs.official(i);
        net::OfficialSnap os;
        os.pos_x = o.pos.x;
        os.pos_y = o.pos.y;
        os.face_x = static_cast<std::int8_t>((o.face.x * Fixed64::fromInt(127)).raw >> Fixed64::FRAC_BITS);
        os.face_y = static_cast<std::int8_t>((o.face.y * Fixed64::fromInt(127)).raw >> Fixed64::FRAC_BITS);
        os.flags = (flag_official_ == i && world_.tickCount() < flag_until_tick_) ? 1 : 0;
        // Bits 1-3 (G5.2): the signal for a ball out, the caller and the referee.
        if ((signal_official_ == i || (signal_official_ >= 0 && i == 0)) && world_.tickCount() < signal_until_tick_)
            os.flags |= static_cast<std::uint8_t>(signal_code_ << 1);
        s.officials.push_back(os);
    }
    return encodeFrame(FrameType::Snapshot, encodeSnapshot(s));
}

// 11/30 — every man's share in an aerial duel (World::aerialWinner: 50 + (his − theirs) × duel_slope) was 50: nothing set
// it, so every duel was a coin flip. Now 50 + share_per_pct × (his real aerial duels won % − 50), his record shrunk 20 duels
// toward 50 (StatsBomb PL 2015/16, mig 5190), clamped 5-95. physics.aerial.share_per_pct (×1000) = 0 → everyone 50, as before.
void GameServer::applyAerials() {
    const std::int64_t k_milli = cfg_.model_params.milli("physics.aerial.share_per_pct", 0);
    if (k_milli == 0) return;
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) return;
    const std::uint8_t per_team = cfg_.slot_count / 2;
    int n = 0;
    for (int t = 0; t < 2; ++t) {
        const persistence::DemoTeam& team = t == 0 ? cfg_.roster_home : cfg_.roster_away;
        if (team.name.empty()) continue;
        const auto won = persistence::loadTeamAerialWon(*db, team.name);
        for (std::uint8_t k = 0; k < per_team && k < won.size(); ++k) {
            if (won[k] < 0) continue;
            std::int64_t share_milli = 50000 + k_milli * (won[k] - 500) / 10;   // ‰ → %, × k
            if (share_milli < 5000) share_milli = 5000;
            if (share_milli > 95000) share_milli = 95000;
            world_.setAerial(static_cast<std::uint8_t>(t == 0 ? k : per_team + k), Fixed64::fromFraction(share_milli, 1000));
            ++n;
        }
    }
    std::printf("fh-game: aerial shares from real duels — %d man/men\n", n);
}

// 11/30 — every man's tackle from his real record. A tackle in reach is won at exactly his tackle_success_pct (World's roll,
// no situation on top), so his real success maps straight onto it: league + from_record × (his − league), his StatsBomb
// PL 2015/16 tackle success shrunk 20 tackles toward the league's (game_technique_real), clamped 20-95. 0 = league for all.
void GameServer::applyTackles() {
    const std::int64_t k_milli = cfg_.model_params.milli("physics.tackle.from_record", 0);
    if (k_milli == 0) return;
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) return;
    const std::int64_t league = cfg_.model_params.integer("physics.tackle.league_pct", 60);
    const std::uint8_t per_team = cfg_.slot_count / 2;
    int n = 0;
    for (int t = 0; t < 2; ++t) {
        const persistence::DemoTeam& team = t == 0 ? cfg_.roster_home : cfg_.roster_away;
        if (team.name.empty()) continue;
        const auto won = persistence::loadTeamTechniqueSuccess(*db, team.name, "defending-tackles-and-duels", static_cast<int>(league), 20);
        for (std::uint8_t k = 0; k < per_team && k < won.size(); ++k) {
            if (won[k] < 0) continue;
            const auto slot = static_cast<std::uint8_t>(t == 0 ? k : per_team + k);
            core::PlayerSkill sk = world_.skillOf(slot);
            std::int64_t pct_milli = league * 1000 + k_milli * (won[k] - league * 10) / 10;
            if (pct_milli < 20000) pct_milli = 20000;
            if (pct_milli > 95000) pct_milli = 95000;
            sk.tackle_success_pct = static_cast<std::int32_t>((pct_milli + 500) / 1000);
            world_.setSkill(slot, sk);
            ++n;
        }
    }
    std::printf("fh-game: tackles from real records — %d man/men\n", n);
}

// 11/30 — every keeper's shot-stopping from his real record. A shot is saved when it comes within his reach for their shot
// (World: physics.keeper.shot_reach_m, fitted to the real 70.4 % of on-target shots saved) — the same for every keeper. Now his
// own: league reach + reach_per_pct cm × (his real save % − the league's), his StatsBomb PL 2015/16 standing + diving saves
// pooled (saved / on target faced), shrunk 40 shots toward the league's 71 %, clamped 30-200 cm. 0 = the league's for all.
void GameServer::applySaves() {
    const std::int64_t k_milli = cfg_.model_params.milli("physics.keeper.reach_per_pct", 0);
    if (k_milli == 0) return;
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) return;
    const std::int64_t league = cfg_.model_params.integer("physics.keeper.league_save_pct", 71);
    const std::int64_t base_cm = cfg_.model_params.milli("physics.keeper.shot_reach_m", 900) / 10;
    const std::uint8_t per_team = cfg_.slot_count / 2;
    int n = 0;
    for (int t = 0; t < 2; ++t) {
        const persistence::DemoTeam& team = t == 0 ? cfg_.roster_home : cfg_.roster_away;
        if (team.name.empty()) continue;
        const auto saved = persistence::loadTeamTechniqueSuccess(*db, team.name, "gk-set-save,gk-dive-save", static_cast<int>(league), 40);
        for (std::uint8_t k = 0; k < per_team && k < saved.size(); ++k) {
            if (saved[k] < 0) continue;
            const auto slot = static_cast<std::uint8_t>(t == 0 ? k : per_team + k);
            // (only keepers carry save records; the keeper flag is set after this, at the spawn)
            core::PlayerSkill sk = world_.skillOf(slot);
            std::int64_t cm_milli = base_cm * 1000 + k_milli * (saved[k] - league * 10) / 10;
            if (cm_milli < 30000) cm_milli = 30000;
            if (cm_milli > 200000) cm_milli = 200000;
            sk.keeper_shot_reach_cm = static_cast<std::int32_t>((cm_milli + 500) / 1000);
            world_.setSkill(slot, sk);
            std::printf("fh-game: %s keeper (slot %d) real save %.1f %% -> shot reach %d cm\n", team.name.c_str(), slot, saved[k] / 10.0, sk.keeper_shot_reach_cm);
            ++n;
        }
    }
    std::printf("fh-game: keepers' reach from real saves — %d keeper(s)\n", n);
}

// R3 — load each man's technique ratings (roster order, like applyRatings) and the technique tree.
void GameServer::applyTechniqueRatings() {
    tq_on_ = cfg_.model_params.fixed("physics.ratings.techniques", 0).raw > 0;
    // the lever test (11/30): physics.kick.err_x (×1000) = EVERY kick's error scaled alike — does kick error decide passes?
    kick_err_x_ = static_cast<std::uint16_t>(cfg_.model_params.milli("physics.kick.err_x", 1000));
    loft_err_x_ = static_cast<std::uint16_t>(cfg_.model_params.milli("physics.kick.loft_err_x", 1000));   // long-ball lever test (11/30)
    tq_rating_.assign(cfg_.slot_count, {});
    if (!tq_on_) return;
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) { tq_on_ = false; return; }
    tq_parent_ = persistence::loadTechniqueParents(*db);
    const std::uint8_t per_team = cfg_.slot_count / 2;
    int n = 0;
    for (int t = 0; t < 2; ++t) {
        const persistence::DemoTeam& team = t == 0 ? cfg_.roster_home : cfg_.roster_away;
        if (team.name.empty()) continue;
        const auto r = persistence::loadTeamTechniqueRatings(*db, team.name);
        for (std::uint8_t k = 0; k < per_team && k < r.size(); ++k) { tq_rating_[t == 0 ? k : per_team + k] = r[k]; n += static_cast<int>(r[k].size()); }
    }
    std::printf("fh-game: technique ratings on — %d rating(s) for this match's men\n", n);
}

// R3 (11/30) — what a technique rating does: for every game_technique_effects row (none = nothing changes) each man's
// rating for that technique (his own, else the nearest ancestor he is rated on; none = no change) moves the effect by
// per_point × (rating − 50), clamped; rows on the same effect multiply. Written as brain params tq.slot<s>.<effect>
// (×1000) the way applyPieces hands over pieces. The R3 finding: kick error does not decide a pass, his choice does.
void GameServer::applyTechniqueEffects(core::ModelParams& mp) {
    loft_err_slot_.assign(cfg_.slot_count, 1000);
    const auto& db = cfg_.plan_db ? cfg_.plan_db : cfg_.db;
    if (!db) return;
    auto effects = persistence::loadTechniqueEffects(*db);
    // harness sweep: tq.pp.<technique>.<effect> (×1000) stands in for the row's per_point (rows ship at 0 until fitted)
    for (auto& e : effects) e.per_point_milli = cfg_.model_params.milli("tq.pp." + e.technique + "." + e.effect, e.per_point_milli);
    effects.erase(std::remove_if(effects.begin(), effects.end(), [](const auto& e) { return e.per_point_milli == 0; }), effects.end());
    if (effects.empty()) return;
    const auto parents = persistence::loadTechniqueParents(*db);
    const std::uint8_t per_team = cfg_.slot_count / 2;
    int moved = 0;
    for (int t = 0; t < 2; ++t) {
        const persistence::DemoTeam& team = t == 0 ? cfg_.roster_home : cfg_.roster_away;
        if (team.name.empty()) continue;
        const auto ratings = persistence::loadTeamTechniqueRatings(*db, team.name, true);   // mig 5176: within his position
        for (std::uint8_t k = 0; k < per_team && k < ratings.size(); ++k) {
            const int slot = t == 0 ? k : per_team + k;
            std::map<std::string, std::int64_t> scale;   // effect → ×1000
            for (const auto& e : effects) {
                std::string code = e.technique;
                int r = -1;
                for (int depth = 0; depth < 6 && r < 0; ++depth) {
                    const auto it = ratings[k].find(code);
                    if (it != ratings[k].end()) { r = it->second; break; }
                    const auto p = parents.find(code);
                    if (p == parents.end()) break;
                    code = p->second;
                }
                if (r < 0) continue;
                std::int64_t d = e.per_point_milli * (r - 50);
                if (d < e.min_milli) d = e.min_milli;
                if (d > e.max_milli) d = e.max_milli;
                auto [it, fresh] = scale.try_emplace(e.effect, 1000);
                it->second = it->second * (1000 + d) / 1000;
            }
            for (const auto& [eff, x] : scale) {
                if (x == 1000) continue;
                if (eff == "loft_err") {   // the World's kick, not the brain: kept here, handed over in applyOrders
                    if (static_cast<std::size_t>(slot) < loft_err_slot_.size()) loft_err_slot_[slot] = static_cast<std::uint16_t>(x < 0 ? 0 : x > 60000 ? 60000 : x);
                } else {
                    mp.setMilli("tq.slot" + std::to_string(slot) + "." + eff, x < 0 ? 0 : x);
                }
                ++moved;
            }
        }
    }
    std::printf("fh-game: technique effects: %zu row(s), %d man-effect(s) off x1\n", effects.size(), moved);
}

// R3 — the kick he was just ordered, named as its technique the way TechniqueOf names an executed one, and his rating for
// it (his own, else the nearest ancestor technique he is rated on; none = ×1): rating r → error × (1.5 − r / 100).
std::uint16_t GameServer::techniqueScale(std::uint8_t slot, const ai::Orders& o) const {
    if (slot >= tq_rating_.size() || tq_rating_[slot].empty()) return 1000;
    core::ActionRecord r;
    r.slot = slot; r.act = o.action; r.first_time = o.first_time; r.die = o.die; r.carry_m = o.carry_m;
    const auto& me = world_.player(slot);
    r.from = math::Vec2{me.pos.x, me.pos.y}; r.to = o.target;
    if (world_.heldRestart()) { r.restart = world_.restartKind(); if (r.restart == core::MatchEventType::ThrowIn) r.done = core::Done::Throw; }
    if (o.die) {   // past their second-last man (as World names it)
        const math::Fixed64 sg = world_.attackDir(me.team);
        math::Fixed64 d1 = -math::Fixed64::fromInt(999), d2 = d1;
        for (std::uint8_t j = 0; j < world_.playerCount(); ++j) {
            if (world_.player(j).team == me.team) continue;
            const math::Fixed64 v = world_.player(j).pos.x * sg;
            if (v > d1) { d2 = d1; d1 = v; } else if (v > d2) d2 = v;
        }
        r.beyond_line = r.to.x * sg > d2;
    }
    const auto tg = ai::concepts::techniqueOf(r, o.why, world_.attackDir(me.team), world_.pitchHalfX());
    if (!tg.primary) return 1000;
    std::string code = tg.primary;
    for (int depth = 0; depth < 6; ++depth) {
        const auto it = tq_rating_[slot].find(code);
        if (it != tq_rating_[slot].end()) return static_cast<std::uint16_t>(1500 - 10 * it->second);
        const auto p = tq_parent_.find(code);
        if (p == tq_parent_.end()) break;
        code = p->second;
    }
    return 1000;
}

void GameServer::applyOrders(std::uint8_t slot, const ai::Orders& o) {
    world_.setIntent(slot, o.move);
    // The brain aims every kick at its order's target (G5.29); a tackle or a dive has none.
    const bool kick = o.action == core::Action::GroundKick || o.action == core::Action::ShortPass ||
                      o.action == core::Action::LoftedKick || o.action == core::Action::Shot;
    if (o.action != core::Action::None)
        world_.setAction(slot, o.action, o.carry_m, o.passTo(), o.first_time, kick ? &o.target : nullptr, o.aim_z, o.die,
                         kick && kick_err_x_ != 1000 ? kick_err_x_ : o.action == core::Action::LoftedKick && loft_err_x_ != 1000 ? loft_err_x_ : o.action == core::Action::LoftedKick && slot < loft_err_slot_.size() && loft_err_slot_[slot] != 1000 ? loft_err_slot_[slot] : kick && tq_on_ ? techniqueScale(slot, o) : static_cast<std::uint16_t>(1000));   // R3 (+ the lever test)
}

// Tactics trainer step 2: a practice match starts from a goal kick (Law 16) — the ball
// in the kicking side's goal area, the taker's kick held practice_preroll_ticks (he walks
// to the ball; G5.69: holding all of him left the keeper on the spawn line) while every
// other man takes the engine's own shape for it, then paused: the coach sees the
// shape and plays it. Silent: nothing goes to clients until the room is shown.
void GameServer::practiceStart() {
    const std::uint8_t team = cfg_.goal_kick_team & 1;
    const Fixed64 gx = world_.pitchHalfX() - world_.pitch().goalAreaDepth();   // the goal area's front edge (Law 1)
    world_.setDeadBall(core::MatchEventType::GoalKick, team, math::Vec3{-world_.attackDir(team) * gx, Fixed64::zero(), Fixed64::zero()});
    last_orders_.assign(cfg_.slot_count, ai::Orders{});
    for (std::uint32_t t = 0; t < cfg_.practice_preroll_ticks; ++t) {
        const int taker = world_.restartTeam() == team ? brain_.restartTaker(world_, team) : -1;
        for (std::uint8_t slot = 0; slot < cfg_.slot_count; ++slot) {
            ai::Orders o = decide(slot);
            if (slot == taker) o.action = core::Action::None;   // he walks to the ball and waits for the coach: no kick
            last_orders_[slot] = o;
            applyOrders(slot, o);
        }
        last_events_ = world_.tick();
    }
    speed_pct_ = 0;
}

// Trainer step 3: a step ends when the pass is received (a man has it), the ball goes
// dead, or it is won off its man (a tackle), or after 20 s — then the freeze.
void GameServer::stepWatch() {
    const auto& b = world_.ball();
    const bool dead = world_.restartTeam() != 0xFF || world_.outStage() != 0;
    bool done = world_.tickCount() >= step_cap_tick_;
    if (step_stage_ == 1) {
        if (!dead && !b.owner) step_stage_ = 2;                                    // it's gone
        else if (b.owner && step_owner_ >= 0 && *b.owner != step_owner_) done = true;   // won off him
        else if (b.owner && step_owner_ < 0 && !dead) step_owner_ = *b.owner;          // the restart's taker has it
    } else if (b.owner || dead) {
        done = true;                                                               // received, or dead
    }
    if (!done) return;
    step_stage_ = 0;
    setSpeedPct(0);
}

// Law 7.2 (mig 5379): the players' half-time interval. Humans holding a slot at the whistle get it (up to the Law's
// fifteen minutes, from the row); brains alone play straight on. The World is frozen on the second half's kick-off,
// the clock at 45:00; clients get the seconds left each second. Any human in the match (or an admin) may end it early.
void GameServer::startInterval() {
    interval_left_ = cfg_.half_time_interval_ticks;
    const Bytes f = encodeFrame(FrameType::Interval, encodeInterval(static_cast<std::uint16_t>(interval_left_ / core::kTickRate)));
    for (const auto& [id, _] : clients_) transport_.send(id, f);
    std::printf("fh-game: half-time interval, %u min (Law 7.2)\n", interval_left_ / (60u * core::kTickRate));
    std::fflush(stdout);
}

Bytes GameServer::disciplineFrame() const {
    std::vector<std::uint8_t> st(world_.playerCount(), 0);
    for (std::uint8_t s = 0; s < st.size(); ++s) st[s] = world_.sentOff(s) ? 2 : world_.cautions(s) ? 1 : 0;
    return encodeFrame(FrameType::Discipline, encodeDiscipline(st));
}

void GameServer::endInterval() {
    if (interval_left_ == 0) return;
    interval_left_ = 0;
    const Bytes f = encodeFrame(FrameType::Interval, encodeInterval(0));
    for (const auto& [id, _] : clients_) transport_.send(id, f);
}

bool GameServer::tickInterval() {
    if (interval_left_ == 0) return false;
    if (slot_owner_.empty()) { endInterval(); return false; }   // the humans left: brains alone play on
    if (interval_left_ == 1) { endInterval(); return true; }
    --interval_left_;
    if (clients_.empty()) return true;
    if (interval_left_ % core::kTickRate == 0) {
        const Bytes f = encodeFrame(FrameType::Interval, encodeInterval(static_cast<std::uint16_t>(interval_left_ / core::kTickRate)));
        for (const auto& [id, _] : clients_) transport_.send(id, f);
    }
    if (interval_left_ % 6 == 0) heartbeat();   // the frozen picture at 5 Hz, as paused
    return true;
}

void GameServer::tickOnce() {
    if (tickInterval()) return;   // Law 7.2: the players are off at half-time
    // AI drives every slot no human holds (claims always override; a
    // released slot reverts to its brain next tick).
    if (last_orders_.size() != cfg_.slot_count) last_orders_.assign(cfg_.slot_count, ai::Orders{});
    for (std::uint8_t slot = 0; slot < cfg_.slot_count; ++slot) {
        // G5.2: a held restart can't wait on a human who's walked away — past
        // kHumanRestartTicks the brain takes it for him.
        const bool stalled = world_.heldRestart() && world_.outStage() == 0 &&
                             world_.tickCount() > world_.restartReadyTick() + kHumanRestartTicks;
        if (slot_owner_.count(slot) && !stalled) {
            last_orders_[slot] = ai::Orders{};
            last_orders_[slot].why = ai::Why::Human;
            continue;
        }
        const ai::Orders o = decide(slot);
        last_orders_[slot] = o;
        applyOrders(slot, o);
    }

    last_events_ = world_.tick();
    if (cfg_.half_time_interval_ticks && !slot_owner_.empty())
        for (const core::MatchEvent& e : last_events_)
            if (e.type == core::MatchEventType::HalfTime) startInterval();   // humans playing: their break
    if (world_.disciplineVersion() != discipline_sent_) {   // Law 12.4 (2.15): a card shown, or a new match's clean slate
        discipline_sent_ = world_.disciplineVersion();
        const Bytes f = disciplineFrame();
        for (const auto& [id, _] : clients_) transport_.send(id, f);
    }
    recognizer_.update(world_, brain_, last_orders_, world_.tickCount());   // labels only (ai/concepts/Recognize)
    if (step_stage_) stepWatch();
    if (world_.restartTeam() == 0xFF) {
        signal_until_tick_ = 0;       // and the arm comes down
    }
    const auto& match_events = last_events_;
    for (const core::MatchEvent& e : match_events)
        if (e.type == core::MatchEventType::Offside) {   // G4.93: his flag goes up
            flag_official_ = world_.lastOffsideCall().assistant;
            flag_until_tick_ = world_.tickCount() + kFlagUpTicks;
        } else if (e.type == core::MatchEventType::ThrowIn || e.type == core::MatchEventType::GoalKick ||
                   e.type == core::MatchEventType::Corner) {
            // G5.2: who called it, and his arm: 1/2 throw, attack toward +x /
            // -x; 3/4 goal kick, at the goal area on the +x / -x end; 5/6
            // corner, at the corner arc on the +x / -x end.
            signal_official_ = world_.lastOutCall().official;
            signal_until_tick_ = world_.tickCount() + kSignalTicks;
            const bool plus = e.type == core::MatchEventType::ThrowIn ? world_.attackSign(e.team) > 0
                                                                     : world_.restartSpot().x.raw > 0;
            const std::uint8_t base = e.type == core::MatchEventType::ThrowIn ? 1
                                      : e.type == core::MatchEventType::GoalKick ? 3 : 5;
            signal_code_ = static_cast<std::uint8_t>(base + (plus ? 0 : 1));
        }
    if (clients_.empty()) return;  // headless idle: nothing to fan out

    for (const core::MatchEvent& e : match_events) {
        EventFrame ev;
        ev.event_type = static_cast<std::uint8_t>(e.type);
        ev.team = e.team;
        ev.tick = world_.tickCount();
        const Bytes frame = encodeFrame(FrameType::Event, encodeEvent(ev));
        for (const auto& [id, _] : clients_) transport_.send(id, frame);
    }

    const Bytes frame = buildSnapshotFrame();
    for (const auto& [id, _] : clients_) transport_.send(id, frame);
    // The brain overlay at ~5 Hz, only to clients that switched it on.
    if (!brain_watchers_.empty() && world_.tickCount() % 6 == 0) sendBrain();
    afterTick();
}

void GameServer::setSpeedPct(std::uint16_t pct) {
    // 0 = paused; else 5 % (slow motion, ~1.5 ticks a second) .. 400 %.
    if (pct > 0 && pct < 5) pct = 5;
    if (pct > 400) pct = 400;
    if (pct == speed_pct_) return;
    speed_pct_ = pct;
    const Bytes frame = encodeFrame(FrameType::Speed, encodeSpeed(SpeedFrame{speed_pct_}));
    for (const auto& [id, _] : clients_) transport_.send(id, frame);
}

void GameServer::heartbeat() {
    if (clients_.empty()) return;
    const Bytes frame = buildSnapshotFrame();
    for (const auto& [id, _] : clients_) transport_.send(id, frame);
    afterTick();
}

void GameServer::sendBrain() {
    BrainFrame bf;
    bf.slots.reserve(last_orders_.size());
    auto dm = [](Fixed64 v) {
        const std::int64_t d = (v * Fixed64::fromInt(10)).raw >> Fixed64::FRAC_BITS;
        return static_cast<std::int16_t>(d < -32000 ? -32000 : (d > 32000 ? 32000 : d));
    };
    for (const ai::Orders& o : last_orders_) {
        BrainEntry e;
        e.why = static_cast<std::uint8_t>(o.why);
        e.target_dm_x = dm(o.target.x);
        e.target_dm_y = dm(o.target.y);
        e.other = o.other >= 0 && o.other < 255 ? static_cast<std::uint8_t>(o.other) : 255;
        {   // 2.2: the concept he's playing out of possession (tactics trainer step 1)
            const auto slot = static_cast<core::SlotIndex>(bf.slots.size());
            e.concept_id = conceptOf(slot, o);
        }
        bf.slots.push_back(e);
    }
    const Bytes frame = encodeFrame(FrameType::Brain, encodeBrain(bf));
    for (const auto& [id, _] : brain_watchers_) transport_.send(id, frame);
    {   // 2.5: who each man's direct opponent is (ai/concepts/DirectOpponent)
        Bytes pairs;
        pairs.push_back(static_cast<std::uint8_t>(cfg_.slot_count));
        for (std::uint8_t s = 0; s < cfg_.slot_count; ++s) {
            // his man's slot (6 bits) and how the pair was made (2 bits: matchup 1, battle 2, nearest 3)
            const int o = brain_.directOpponent(s);
            const int how = static_cast<int>(brain_.directHow(s));
            pairs.push_back(o >= 0 && o < 63 ? static_cast<std::uint8_t>(o | (how << 6)) : std::uint8_t{255});
        }
        const Bytes pf = encodeFrame(FrameType::Pairs, pairs);
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, pf);
        // 2.6: and whether each can reach his man while a pass to him travels (ai/concepts/PressingDistance)
        Bytes reach;
        reach.push_back(static_cast<std::uint8_t>(cfg_.slot_count));
        for (std::uint8_t s = 0; s < cfg_.slot_count; ++s) {
            const auto& r = brain_.pressReach(s);
            const bool has = r.man >= 0 && !r.man_on_ball;
            const std::int64_t dmv = (r.reach_m * Fixed64::fromInt(10)).raw >> Fixed64::FRAC_BITS;
            const std::uint16_t v = !has ? 0xFFFF : static_cast<std::uint16_t>(dmv < 0 ? 0 : (dmv > 65000 ? 65000 : dmv));
            reach.push_back(static_cast<std::uint8_t>(v & 0xFF));
            reach.push_back(static_cast<std::uint8_t>(v >> 8));
            reach.push_back(static_cast<std::uint8_t>((r.in ? 1 : 0) | (r.man_on_ball ? 2 : 0) | (r.goal_side ? 4 : 0)));
            reach.push_back(r.help);
        }
        const Bytes rf = encodeFrame(FrameType::Reach, reach);
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, rf);
        // 2.7: and who each man hides from the ball (ai/concepts/CoverShadow)
        Bytes sh;
        sh.push_back(static_cast<std::uint8_t>(cfg_.slot_count));
        sh.push_back(static_cast<std::uint8_t>((brain_.shadowBodyM() * Fixed64::fromInt(10)).raw >> Fixed64::FRAC_BITS));
        for (std::uint8_t t = 0; t < 2; ++t) {
            const int r = brain_.shadowScreen(t);
            sh.push_back(r >= 0 && r < 255 ? static_cast<std::uint8_t>(r) : std::uint8_t{255});
        }
        for (std::uint8_t s = 0; s < cfg_.slot_count; ++s) {
            const std::uint32_t m = brain_.hiddenBy(s);
            for (int b = 0; b < 4; ++b) sh.push_back(static_cast<std::uint8_t>((m >> (8 * b)) & 0xFF));
        }
        const Bytes sf = encodeFrame(FrameType::Shadow, sh);
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, sf);
        // 2.8: each team's phase — the team machine every player's own state sits under
        const Bytes ph = encodeFrame(FrameType::Phase, Bytes{static_cast<std::uint8_t>(brain_.phaseOf(0)), static_cast<std::uint8_t>(brain_.phaseOf(1))});
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, ph);
        // 2.9: each man's own state — the state machine's real answer, not a guess from his order
        Bytes stf;
        stf.push_back(static_cast<std::uint8_t>(cfg_.slot_count));
        for (std::uint8_t s = 0; s < cfg_.slot_count; ++s) {
            const ai::PlayerState* st = brain_.stateOf(s);
            std::string code = st ? st->name() : "";
            for (const auto& [name, c] : cfg_.state_codes) if (name == code) { code = c; break; }
            if (code.size() > 40) code.resize(40);
            stf.push_back(static_cast<std::uint8_t>(code.size()));
            stf.insert(stf.end(), code.begin(), code.end());
        }
        const Bytes sf2 = encodeFrame(FrameType::States, stf);
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, sf2);
        // 2.10: the concept machines that are awake (asleep ones are not sent)
        Bytes mf;
        mf.push_back(static_cast<std::uint8_t>(cfg_.slot_count));
        for (std::uint8_t s = 0; s < cfg_.slot_count; ++s) {
            const std::size_t at = mf.size();
            mf.push_back(0);
            for (int m = 1; m <= ai::concepts::kMachineCount; ++m) {
                const auto& ms = brain_.machineOf(s, static_cast<ai::concepts::MachineId>(m));
                if (ms.state == ai::concepts::kAsleep) continue;
                mf.push_back(static_cast<std::uint8_t>(m));
                mf.push_back(ms.state);
                mf.push_back(ms.other >= 0 && ms.other < 255 ? static_cast<std::uint8_t>(ms.other) : std::uint8_t{255});
                ++mf[at];
            }
            // 11/28: the generated machines (Machines.gen.hpp, ai/concepts/Recognize) — same frame, numbers 17+
            for (int m = ai::concepts::gen::kFirst; m <= ai::concepts::gen::kLast; ++m) {
                const auto& ms = recognizer_.of(s, m);
                if (ms.state == ai::concepts::kAsleep) continue;
                mf.push_back(static_cast<std::uint8_t>(m));
                mf.push_back(ms.state);
                mf.push_back(ms.other >= 0 && ms.other < 255 ? static_cast<std::uint8_t>(ms.other) : std::uint8_t{255});
                ++mf[at];
            }
        }
        const Bytes mfr = encodeFrame(FrameType::Machines, mf);
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, mfr);
        // 2.12: who has the ball as each man reads it himself (his own phase; 0x80 = the ball has turned, he has not read it yet)
        Bytes pr;
        pr.push_back(static_cast<std::uint8_t>(cfg_.slot_count));
        for (std::uint8_t s = 0; s < cfg_.slot_count; ++s)
            pr.push_back(static_cast<std::uint8_t>(static_cast<std::uint8_t>(brain_.phaseOfPlayer(s)) | (brain_.readingTurn(s) ? 0x80 : 0)));
        const Bytes prf = encodeFrame(FrameType::PossRead, pr);
        for (const auto& [id, _] : brain_watchers_) transport_.send(id, prf);
    }
}

bool GameServer::slotClaimedBy(std::uint8_t slot, ClientId client) const {
    auto it = slot_owner_.find(slot);
    return it != slot_owner_.end() && it->second == client;
}

}  // namespace fh::game::server
