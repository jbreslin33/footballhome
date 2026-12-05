// game/src/core/World.hpp
//
// The authoritative world: player entities + the ball, advanced by tick().
// G1 scope: planar locomotion, automatic first-touch possession, glue
// dribble, ground/lofted kicks, bouncing 3D ball, arcade boundary walls
// ([FH] placeholder until G3 restarts), goal detection with kickoff reset.
// Slot-count agnostic by construction (DESIGN.md §3).

#pragma once

#include "core/Ball.hpp"
#include "core/BallFlight.hpp"
#include "core/Footsteps.hpp"
#include "core/Locomotion.hpp"
#include "core/Officials.hpp"
#include "core/Pitch.hpp"
#include "core/PlayerSkill.hpp"
#include "core/Clock.hpp"
#include "core/Intent.hpp"
#include "math/Fixed64.hpp"
#include "math/Vec3.hpp"

#include <cstdint>
#include <vector>

namespace fh::game::core {

using SlotIndex = std::uint8_t;

// Player body radius (m) for circle-circle collision [v1 Slice 27].
inline const math::Fixed64 kPlayerRadius = math::Fixed64::fromFraction(45, 100);
// Body height for blocking a ball (G4.25): below this a shot hits a body.
inline const math::Fixed64 kBodyHeight = math::Fixed64::fromFraction(18, 10);

// Kick actions carried in PLAYER_INTENT's `action` field (PROTOCOL.md §4).
enum class Action : std::uint8_t {
    None       = 0,
    GroundKick = 1,  // 14 m/s — drive / long pass / shot
    LoftedKick = 2,  // 12 m/s + rise — chip / clearance
    ShortPass  = 3,  // 8 m/s — feet-to-feet inside ~15 m (G4 passing)
    Shot       = 4,  // 18 m/s — a placed strike
    Tackle     = 5,  // committed dive at an opponent's carried ball (G4.6)
    Dive       = 6,  // keeper's launch along the move vector (G4.51)
};

struct PlayerState {
    math::Vec3 pos{};   // z stays 0 for players (locomotion is planar)
    math::Vec3 vel{};   // metres / second, fixed point
    std::uint8_t team = 0;  // steal contests are opponent-only
    // Ticks of post-tackle stun: no movement, no actions. The price of
    // diving in — what makes beating a defender possible.
    std::int32_t recovery_ticks = 0;
    // WHY he's recovering (G4.27, presentation only — not hashed; the
    // ticks above carry the gameplay): 1 = went to ground in a tackle,
    // 2 = dispossessed, knocked off balance, 3 = landed from a keeper dive.
    std::uint8_t recovery_kind = 0;
    // Keeper dive (G4.51): ticks still airborne — ballistic, no steering.
    std::int32_t dive_ticks = 0;
    // Last movement direction (unit-ish); kick/carry direction when the
    // current intent is idle. Set at spawn to face the opponent goal.
    math::Vec2 face{math::Fixed64::one(), math::Fixed64::zero()};
    // max_speed is a per-player attribute (registry-backed from G2 on).
    math::Fixed64 max_speed{};
};

// Match events emitted by tick(). Wire ids in PROTOCOL.md §7 match these
// values exactly — append-only, never renumber.
enum class MatchEventType : std::uint8_t {
    Goal     = 1,  // team = scorer
    ThrowIn  = 2,  // team = awarded
    GoalKick = 3,  // team = awarded
    Corner   = 4,  // team = awarded
    Kickoff  = 5,  // team = awarded (after goals and at period starts)
    HalfTime = 6,  // team unused
    FullTime = 7,  // team unused
    TackleWon  = 8,  // team = tackler's
    TackleLost = 9,  // team = tackler's (beaten, in recovery)
    Offside    = 10, // team = the AWARDED (defending) team
    Foul       = 11, // team = the fouler's (G5.28, Law 12), advantage or not
    FreeKick   = 12, // team = awarded (the fouled side)
    Penalty    = 13, // team = awarded (G5.40, Law 14: a foul in the fouler's own penalty area)
    DropBall   = 14, // team = awarded (G5.146, Law 8: the referee stopped play — injury, a stoppage — to the side that last touched it)
    Caution    = 15, // team = the cautioned man's (Law 12.4, mig 5384); the man: World::cautions / DISCIPLINE
    SendingOff = 16, // team = the dismissed man's (Law 12.4); a second caution or a straight red; he leaves when it is shown
    Abandoned  = 17, // team = the side left with fewer than Law 3's minimum; the match ends there (then as FullTime)
};

struct MatchEvent {
    MatchEventType type;
    std::uint8_t team = 0;
};

// R2 of a rating for every action (11/30, docs/game-brains.md): every action a man EXECUTED this tick, as plain facts — what
// ai/concepts/TechniqueOf reads to name it as a taxonomy technique (game_techniques.code). Record only: nothing in the sim
// reads it back, so matches are unchanged.
enum class Done : std::uint8_t { Kick, Throw, HeadPass, HeadGoal, HeadClear, HeadNod, TackleWon, TackleLost,
                                 Receive, Intercept, Block, KeeperSave };   // receive / intercept / save carry ok (kept it, or not)
struct ActionRecord {
    std::uint8_t slot = 0;
    Done done = Done::Kick;
    Action act = Action::None;          // the kick's kind (Kick / Throw)
    bool first_time = false, die = false, weak = false, aimed = false, duel = false, glance = false;
    bool ok = true;                     // a receive kept / an interception kept / a save held (false: it bobbled away)
    bool dive = false;                  // a keeper's save made in a dive
    std::uint8_t beaten = 0xFF;         // a header won in a duel: the man he beat (11/30, record only — per-man aerial duels)
    bool beyond_line = false;           // a kick sent past the opponents' second-last man (a through ball, if weighted to die)
    bool on_target = false;             // a save: the shot was going in (between the posts, under the bar) when he touched it
    MatchEventType restart = MatchEventType::FullTime;   // the held restart it was taken from; FullTime = open play
    std::int32_t carry_m = 0;           // a pass's weight / a loft's first bounce (m); 0 = none
    math::Vec2 from{};                  // where it was struck
    math::Vec2 to{};                    // where it was sent (a kick: struck point + direction × carry_m; else = from)
    math::Fixed64 speed{}, rise{};      // launch speed and its upward part (m/s)
};

class World {
public:
    // All players share max_speed until attributes land (G2). Pitch half
    // extents bound the lines and the goal mouths. half_length_ticks = 0
    // means an untimed sandbox (no halves, score still kept).
    World(SlotIndex player_count, math::Fixed64 max_speed,
          const Pitch& pitch, std::uint32_t half_length_ticks = 0);
    // The Law 1 markings on a pitch of this size (unit tests).
    World(SlotIndex player_count, math::Fixed64 max_speed,
          math::Fixed64 pitch_half_x, math::Fixed64 pitch_half_y,
          std::uint32_t half_length_ticks = 0)
        : World(player_count, max_speed, Pitch{}.resized(pitch_half_x, pitch_half_y), half_length_ticks) {}

    // Record the latest intent for a slot. Last write before tick() wins —
    // movement is sampled; a non-None action LATCHES until consumed by the
    // tick (so a tap between ticks is never lost).
    void setIntent(SlotIndex slot, const MoveIntent& intent);
    // carry_m (G4.48) — a LoftedKick aimed to first bounce this many
    // metres away (power from the flight law, kLoftLaunchRatio); 0 = the
    // preset 12 + 6 m/s chip. Other actions ignore it.
    // carry_m on a ShortPass / GroundKick (G4.81): weighted to arrive at a
    // man that far away (core::weightedPassSpeed); 0 = the preset speed.
    // pass_to: the mate it is played to (ball().pass_to), 0xFF = nobody.
    // first_time (G4.95): a kick he hits without taking a touch first — a
    // clearance — goes inside his control touch, at 1.5x the strike error.
    // die (G5.57): a GroundKick weighted to come to rest carry_m away (dieAtSpeed),
    // not to arrive there at kPassArriveSpeed — the ball into space.
    // aim (G5.29): the point he kicks at, if set — he can carry one way and
    // pass another; unset (a human's press), the kick goes where he pushes.
    void setAction(SlotIndex slot, Action action, std::uint8_t carry_m = 0,
                   std::uint8_t pass_to = 0xFF, bool first_time = false,
                   const math::Vec2* aim = nullptr, math::Fixed64 aim_z = math::Fixed64::zero(), bool die = false,
                   std::uint16_t tq_scale_milli = 1000);   // R3: his rating for THIS kick's technique, as an error scale (1000 = ×1)

    // Spawn/reset placement (scenario setup, not gameplay). `face` is the
    // initial kick/carry direction (toward the opponent goal).
    void placePlayer(SlotIndex slot, const math::Vec3& pos,
                     const math::Vec2& face);
    // Scenario setup (tests, painted situations), like placePlayer.
    void placeBall(const BallState& b) { ball_ = b; }
    // Scenario setup: a player already on the move (a runner mid-run).
    void placeVelocity(SlotIndex slot, const math::Vec3& vel) { players_[slot].vel = vel; }
    // A brain's picture, not gameplay (G4.66): in a COPY of the world, put
    // a man where one player believes he is. Nothing else about him changes.
    void seePlayerAt(SlotIndex slot, const math::Vec3& pos) { players_[slot].pos = pos; }
    void setTeam(SlotIndex slot, std::uint8_t team);
    void setKeeper(SlotIndex slot, bool keeper);
    // G4.51: the shared dive timings (mig 678); G4.52: each slot's Body.
    void setLocomotion(const Locomotion& l) { loco_ = l; }
    // G5.77 (§8.178): the footstep body — velocity changes only through a planted foot.
    void setFootsteps(const Footsteps& f) { steps_ = f; }
    const FootState& feet(SlotIndex slot) const { return feet_[slot]; }
    const Locomotion& locomotion() const noexcept { return loco_; }
    // G4.87: how the ball flies (air drag) — the one law World and Brain share.
    void setBallFlight(const BallFlight& f) { ball_flight_ = f; }
    math::Fixed64 keeperReach() const noexcept { return keeper_reach_; }
    // §8.246: an outfielder's reach to a ball on the ground (physics.ball.reach_m; no row = kBallControlRadius).
    math::Fixed64 controlRadius() const noexcept { return control_r_.raw > 0 ? control_r_ : kBallControlRadius; }
    bool keeperShotsOnly() const noexcept { return keeper_shots_only_; }   // 12/01: physics.keeper.shots_only
    // 12/01: the height a keeper takes the ball with his hands (physics.keeper.catch_z_m; no row = kKeeperReachZ)
    math::Fixed64 keeperReachZ() const noexcept { return keeper_catch_z_.raw > 0 ? keeper_catch_z_ : kKeeperReachZ; }
    // 12/01: their kick in flight is a SHOT (with physics.keeper.shots_only; else any fast ball of theirs counts, as before)
    bool theirKickIsShot() const noexcept { return !keeper_shots_only_ || strike_at_goal_; }
    math::Fixed64 keeperShotReach() const noexcept { return keeper_shot_reach_.raw > 0 ? keeper_shot_reach_ : keeper_reach_; }
    math::Fixed64 shotLift(math::Fixed64 v, math::Fixed64 d, math::Fixed64 h) const;
    const BallFlight& ballFlight() const noexcept { return ball_flight_; }
    // Law 2: the match ball (its size and mass), held by the flight that uses them.
    const MatchBall& matchBall() const noexcept { return ball_flight_.ball(); }
    // G5.232 (§8.338): the speed a ground pass to a man d metres away ARRIVES at, and the strike that
    // gets it there. A real short pass is played softer (DFL touch-to-touch pace 9.3 / 11.6 / 13.4 m/s
    // at 5-10 / 10-20 / 20-30 m; one 9 m/s arrival gave 10.8 / 11.9 / 13.2): physics.pass.arrive_short
    // at 5 m and under, rising evenly to kPassArriveSpeed at physics.pass.arrive_full_m. No row = 9 flat.
    math::Fixed64 passArrive(math::Fixed64 d) const;
    math::Fixed64 passSpeed(math::Fixed64 d) const;
    // G5.155 (§8.260): the flight level of the loft kicker would strike now (BallFlight::kLevels
    // equal shares, one roll his spell on the ball: what his reads and the kick both use).
    int loftLevel(SlotIndex kicker) const;
    void setBody(SlotIndex slot, const Body& b) {
        if (slot < bodies_.size()) bodies_[slot] = b;
    }
    const Body& body(SlotIndex slot) const { return bodies_[slot]; }
    void setAerial(SlotIndex slot, math::Fixed64 a) { if (slot < bodies_.size()) bodies_[slot].setAerial(a); }
    // G5.3: the ball in the air is contested. Off until the DB sets a radius.
    void configureAerial(const ModelParams& p);
    // G5.4 (§8.102): real time on the ball. Off unless the rows exist.
    void configureTempo(const ModelParams& p);
    // G5.78 (§8.179): the carried ball rolls and the carrier touches it (DFL carries). On by default.
    void configureDribble(const ModelParams& p);
    std::uint32_t dribbleTouches() const noexcept { return dribble_touches_; }
    // G5.132 (§8.233) diagnostics: the carrier 1 s+ into his spell, in play, per tick — not state.
    struct CarryDiag { long n = 0, chase = 0, wfull = 0, steps = 0, contact = 0; math::Fixed64 wish{}, after{}, desire{}, gait{}, top{}, vw{}, v0{}, v1{}, ang{}; long vb[8] = {}, vwb[8] = {}; };   // sums, Fixed64 (no floats in core, §9; a match's carry ticks × ≤10 stays far inside its range)
    const CarryDiag& carryDiag() const noexcept { return carry_diag_; }
    std::uint64_t lastTouchTick() const noexcept { return last_touch_tick_; }
    std::uint64_t deflectedTick() const noexcept { return deflected_tick_; }
    std::uint8_t deflectedKind() const noexcept { return deflected_kind_; }
    std::uint8_t deflectedTeam() const noexcept { return deflected_team_; }   // G5.264: whose body it came off
    math::Vec2 deflectedAt() const noexcept { return deflected_at_; }   // G5.234: where (harness)   // G5.203: last deflection (harness)
    std::uint32_t dribbleLost() const noexcept { return dribble_lost_; }   // a heavy touch: loose
    std::uint32_t pressTouchErrors() const noexcept { return press_err_n_; }
    std::uint32_t nicks() const noexcept { return nick_n_; }   // G5.259: taken off his feet by a man beside / behind / in front, no tackle   // G5.258: touches knocked off his line by a man on him
    // G5.79 (§8.180): kicks off a plant foot. Each player's strong foot (0 = right, 1 = left) and his
    // weak-foot habit; the foot of his last kick (on the wire); and the kicks that waited for a plant.
    void configureKicks(const ModelParams& p);
    std::uint8_t strongFoot(SlotIndex s) const { return s < strong_.size() ? strong_[s] : 0; }
    std::uint8_t lastKickFoot(SlotIndex s) const { return s < kick_foot_.size() ? kick_foot_[s] : 0; }
    // G5.112: what his last kick was — 0 none / short pass, 1 ground kick, 2 lofted, 3 shot (viewer's clip pick).
    std::uint8_t lastKickKind(SlotIndex s) const { return s < kick_kind_.size() ? kick_kind_[s] : 0; }
    bool lastKickDie(SlotIndex s) const { return s < die_.size() && die_[s]; }   // §8.236: his last ground kick weighted to die (G5.57)
    bool lastKickWeak() const noexcept { return last_kick_weak_; }
    std::uint32_t lastKickWait() const noexcept { return last_kick_wait_; }   // ticks his last kick waited for reach + plant
    std::uint32_t kicksWaited() const noexcept { return kicks_waited_; }
    std::uint32_t kickWaitTicks() const noexcept { return kick_wait_ticks_; }
    std::uint32_t kicksCancelled() const noexcept { return kicks_cancelled_; }
    std::uint32_t firstTouches() const noexcept { return first_touches_; }   // G5.80
    std::uint32_t steals() const noexcept { return steals_; }              // the touch-to-steal contest won
    // G5.28 (Law 12): a challenge on the man on the ball is a foul at the real
    // share for the third it is in (StatsBomb PL 2015/16: fouls ÷ (tackle duels +
    // fouls)); the referee plays advantage at the real share; else a free kick to
    // the fouled side where it happened, dead for a real roll (DFL), as is the
    // kick-off after a goal. Defaults are the real numbers; rows override.
    void configureFouls(const ModelParams& p);
    std::uint32_t fouls(std::uint8_t team) const noexcept { return fouls_[team & 1]; }
    // Law 12.1/12.4 (mig 5384): each foul is careless (the free kick alone), reckless (a caution) or with excessive
    // force (a sending-off), at the real shares of fouls carded (StatsBomb PL 15/16); a second caution sends him off.
    // A man sent off leaves the field — no intents, no part in play; every loop over the men skips him (sentOff) —
    // and if he was the keeper the outfielder nearest his goal takes the gloves (no substitutes). Fewer than Law 3's
    // seven on a side and the match is abandoned. A sending-off stops play (Law 12.4: no advantage for serious foul play
    // or a second caution).
    std::uint8_t cautions(SlotIndex s) const noexcept { return s < cautions_.size() ? cautions_[s] : 0; }
    bool sentOff(SlotIndex s) const noexcept { return s < sent_off_.size() && sent_off_[s]; }
    int onField(std::uint8_t team) const;
    std::uint32_t yellowCards(std::uint8_t team) const noexcept { return yellows_[team & 1]; }   // cautions, the second included
    std::uint32_t secondYellows(std::uint8_t team) const noexcept { return second_yellows_[team & 1]; }
    std::uint32_t redCards(std::uint8_t team) const noexcept { return reds_[team & 1]; }          // straight reds
    std::uint32_t abandonedMatches() const noexcept { return abandoned_; }
    std::uint32_t disciplineVersion() const noexcept { return discipline_ver_; }   // bumps on every card (the server resends DISCIPLINE)
    int aerialDuels() const { return aerial_duels_; }
    int aerialLone() const { return aerial_lone_; }
    const std::vector<ActionRecord>& actionLog() const noexcept { return action_log_; }   // R2: this tick's executed actions
    int headersAtGoal(int team) const { return headers_at_goal_[team]; }
    int headersPass(int team) const { return headers_pass_[team]; }   // G5.181
    int headersClear(int team) const { return headers_clear_[team]; }
    int bodyBlocks(int team) const { return body_blocks_[team]; }   // G5.9: by the blocking team
    bool reactReach() const { return react_reach_; }   // G5.165
    math::Fixed64 reactBody() const { return react_body_m_.raw > 0 ? react_body_m_ : kPlayerRadius; }   // G5.200 (§8.306)
    bool lastBlockShot() const { return block_was_shot_; }   // G5.164: the last body block stopped a shot
    struct ChargeDiag { long kicks = 0, kept = 0, loose = 0; long by_kicks[4][5] = {}, by_kept[4][5] = {}, by_loose[4][5] = {}; long tl[4] = {}, gl[4] = {}, rtl[4] = {}; long widest[2][4] = {}, rtl0_from[4] = {}; };   // G5.167: widest mate at the kick [near/far side][band]; a pass met 0-5 m off the touchline, where its man stood at the kick   // rtl: a mate's kick received, by m off the touchline   // tl / gl: kicks by m off the touchline 0-5/5-10/10-20/20+, off the goal line it attacks 0-18/18-35/35-70/70+   // [act][their nearest at the kick: 0-1 / 1-2 / 2-3 / 3-5 / 5+ m]   // G5.165: open-play non-shot kicks; their touch in its first 0.4 s / 8 m
    const ChargeDiag& chargeDiag() const { return charge_; }
    void setMaxSpeed(SlotIndex slot, math::Fixed64 v) {
        if (slot < players_.size()) players_[slot].max_speed = v;
    }
    bool isKeeper(SlotIndex slot) const { return keeper_[slot]; }
    // G5.23 (§8.121): each player's skill (the physics of how well he does it).
    void setSkill(SlotIndex slot, const PlayerSkill& s) { if (slot < skill_.size()) skill_[slot] = s; }
    void setSkillAll(const PlayerSkill& s) { skill_.assign(skill_.size(), s); }
    const PlayerSkill& skillOf(SlotIndex slot) const { return skill_[slot]; }
    void setMatchSeed(std::uint64_t seed) { match_seed_ = seed; assignFeet(); }
    std::uint64_t matchSeed() const noexcept { return match_seed_; }

    // Advance one tick. Returns match events (usually empty).
    std::vector<MatchEvent> tick();

    const PlayerState& player(SlotIndex slot) const { return players_[slot]; }
    const BallState& ball() const noexcept { return ball_; }
    SlotIndex playerCount() const noexcept {
        return static_cast<SlotIndex>(players_.size());
    }
    std::uint64_t tickCount() const noexcept { return clock_.tick(); }
    std::uint8_t score(std::uint8_t team) const { return score_[team & 1]; }
    std::uint8_t period() const noexcept { return period_; }
    // Law 8.1 (mig 5381): which end each team attacks — +1 the +x goal, -1 the -x goal. Home attacks +x in the
    // first half; at half-time the teams change ends (changeEnds). Every "which way is forward / whose goal is
    // this" in the engine asks here, never "team 0 = +x".
    int attackSign(std::uint8_t team) const noexcept { return attack_[team & 1]; }
    math::Fixed64 attackDir(std::uint8_t team) const noexcept {
        return attack_[team & 1] > 0 ? math::Fixed64::one() : -math::Fixed64::one();
    }
    math::Fixed64 ownGoalX(std::uint8_t team) const noexcept { return attack_[team & 1] > 0 ? -half_x_ : half_x_; }
    // The team defending / attacking the goal at end_sign (+1 the +x goal, -1 the -x goal).
    std::uint8_t defenderOfEnd(int end_sign) const noexcept { return attack_[0] == -end_sign ? 0 : 1; }
    std::uint8_t attackerOfEnd(int end_sign) const noexcept { return attack_[0] == end_sign ? 0 : 1; }
    // Law 8.1: change ends at half-time (on by default; a measuring harness may keep the ends, the field being
    // symmetric — GAME_KEEP_ENDS, tools/match_main.cpp).
    void setChangeEnds(bool on) noexcept { change_ends_ = on; }
    // Law 10.1 (mig 5382): would a ball crossing the goal line here be a goal — the WHOLE ball between the posts and
    // under the crossbar (y its centre across, z its underside, as the World keeps it).
    bool wholeBallInGoal(math::Fixed64 y, math::Fixed64 z) const noexcept;
    std::uint32_t woodworkHits() const noexcept { return woodwork_hits_; }     // every contact with the frame
    std::uint32_t woodworkShots() const noexcept { return woodwork_shots_; }   // shots off the frame, once each (StatsBomb "Post")
    std::uint32_t matchClockTicks() const noexcept { return match_clock_; }
    std::uint32_t halfEndTicks() const noexcept { return half_end_; }   // §8.250: 0 = untimed or not set yet
    // 0xFF = live ball; else the team awaiting a dead-ball first touch.
    std::uint8_t restartTeam() const noexcept { return restart_team_; }
    // Goal kick (Law 16): the team that must stay OUT of the kicker's
    // penalty area until the ball is kicked; 0xFF = none. Outlives
    // restartTeam(), which clears when the keeper settles the ball.
    std::uint8_t boxClearTeam() const noexcept { return box_clear_team_; }
    // The dead ball (G5.2). What the restart is and where it is taken (valid
    // while restartTeam() is set); a throw-in, goal kick or corner stays dead
    // until the taker PLAYS it — heldRestart() — not when he reaches it.
    MatchEventType restartKind() const noexcept { return restart_kind_; }
    const math::Vec3& restartSpot() const noexcept { return restart_spot_; }
    std::uint64_t restartReadyTick() const noexcept { return restart_ready_tick_; }
    bool heldRestart() const noexcept {
        return restart_team_ != 0xFF && (restart_kind_ == MatchEventType::ThrowIn ||
                                         restart_kind_ == MatchEventType::GoalKick ||
                                         restart_kind_ == MatchEventType::Corner ||
                                         restart_kind_ == MatchEventType::Penalty);
    }
    // Law 14 (G5.40): a penalty awarded and not yet kicked — everyone but the
    // taker and the defending keeper outside the area and the arc, behind the ball.
    bool penaltySetup() const noexcept { return restart_team_ != 0xFF && restart_kind_ == MatchEventType::Penalty; }
    // Law 8.2 (mig 5380): the one player a dropped ball is dropped for (the defending keeper when the ball was in
    // his penalty area, else the carrier, or with it free the nearest of the side that last touched it); 0xFF =
    // none. Only he may touch it first.
    SlotIndex dropFor() const noexcept {
        return restart_team_ != 0xFF && restart_kind_ == MatchEventType::DropBall ? drop_for_ : static_cast<SlotIndex>(0xFF);
    }
    // Law 8.1 (mig 5380): the referee's kick-off signal — every player in his own half (the taker `taker` aside),
    // the defending side kickoffDistance() from the ball. Until then the kick-off cannot be taken.
    bool kickoffSet(SlotIndex taker) const;
    // Law 7.4: a penalty awarded, or kicked and not yet completed — the half is extended until it is.
    bool penaltyPending() const noexcept { return penaltySetup() || penalty_open_; }
    bool takingThrow(SlotIndex slot) const noexcept {
        return heldRestart() && restart_kind_ == MatchEventType::ThrowIn && ball_.owner && *ball_.owner == slot;
    }
    // 0 = in play (or dead at its spot); 1 = over the line, the call to come;
    // 2 = called, the ball not yet back at its spot.
    std::uint8_t outStage() const noexcept { return out_stage_; }
    std::uint64_t outTick() const noexcept { return out_tick_; }
    // The official's last out-of-play call, and the ones he gave the wrong
    // way (harness only; derived, not hashed).
    const OutCall& lastOutCall() const noexcept { return last_out_; }
    std::uint32_t wrongOutCalls() const noexcept { return wrong_out_; }
    // Offside (G4.8; G4.88): offsideMask() is the TRUTH — who is in an
    // offside position (the players know, and the brains read it); the
    // whistle follows the assistant's call, calledOffsideMask().
    std::uint32_t offsideMask() const noexcept { return offside_mask_; }
    std::uint32_t calledOffsideMask() const noexcept { return called_mask_; }
    std::uint8_t offsideTeam() const noexcept { return offside_team_; }
    // The officials (G4.88): bodies on the pitch, not player slots.
    Officials& officials() noexcept { return officials_; }
    const Officials& officials() const noexcept { return officials_; }
    // The assistant's last offside judgement, and the calls that went wrong
    // against the truth (harness only; derived, not hashed): whistles for a
    // man who was onside, and touches by an offside man nobody flagged.
    const OffsideCall& lastOffsideCall() const noexcept { return last_call_; }
    std::uint32_t wrongOffsideWhistles() const noexcept { return wrong_whistles_; }
    std::uint32_t missedOffsides() const noexcept { return missed_offsides_; }
    // Transition clock (G4.11): which team LOST the ball last, and when.
    std::uint8_t lastLosingTeam() const noexcept { return losing_team_; }
    std::uint64_t turnoverTick() const noexcept { return turnover_tick_; }
    // G4.73 (read by the brains; not hashed — derived, never fed back):
    // the tick the ball's owner got it, and the last bad touch (a control
    // bobble) — who and when (0xFF / 0 = none yet).
    std::uint64_t ownedAtTick() const noexcept { return owned_at_tick_; }
    // G5.182 (§8.288): he is on the ball from a free kick (live at his first touch), the same spell
    bool freeKickSpell(SlotIndex slot) const noexcept { return fk_taker_ == slot && ball_.owner && *ball_.owner == slot && owned_at_tick_ == fk_tick_; }
    std::uint8_t badTouchSlot() const noexcept { return bad_touch_slot_; }
    std::uint64_t badTouchTick() const noexcept { return bad_touch_tick_; }
    // G4.85: the tick the free ball's current flight began — a kick, a
    // poke off a tackle, a body block or a bobble (what everyone reacts to).
    std::uint64_t flightTick() const noexcept { return flight_tick_; }
    // G4.92: the owner can't kick before this tick — his control touch.
    std::uint64_t controlUntilTick() const noexcept { return control_until_tick_; }
    std::uint64_t holdUntilTick() const noexcept { return hold_until_tick_; }
    // Where the ball was won (G4.18): a COUNTER starts from a deep win;
    // a recovered rebound in their box is a scramble, not a transition.
    math::Fixed64 turnoverBallX() const noexcept { return turnover_ball_x_; }
    // Which team touched the ball last — a ball in flight still "belongs"
    // to its kicker's team for possession accounting (G4.1 metric gap).
    std::uint8_t lastTouchTeam() const noexcept { return last_touch_team_; }
    // Law 1: the pitch and its markings (mig 5370).
    const Pitch& pitch() const noexcept { return pitch_; }
    math::Fixed64 pitchHalfX() const noexcept { return half_x_; }
    math::Fixed64 pitchHalfY() const noexcept { return half_y_; }

private:
    void tickPlayers();
    void tickTackles(std::vector<MatchEvent>& events);
    void tickDives();
    void tickPossessionAndKicks(std::vector<MatchEvent>& events);
    void tickFreeBall(std::vector<MatchEvent>& events);
    void awardKickoff(std::uint8_t team, std::vector<MatchEvent>& events);
public:
    // Phases of play (G4.58): a coach's restart. A dead ball only `team`
    // may touch first (keeper's ball, corner, kick-off), or the ball live
    // at one player's feet (open-play phases). Players are placed by the
    // caller (placePlayer).
    void setDeadBall(MatchEventType type, std::uint8_t team, const math::Vec3& spot) {
        std::vector<MatchEvent> ev;
        if (type == MatchEventType::Kickoff) awardKickoff(team, ev); else awardRestart(type, team, spot, ev);
    }
    void giveBall(SlotIndex slot);
private:
    void awardRestart(MatchEventType type, std::uint8_t team,
                      const math::Vec3& spot, std::vector<MatchEvent>& events);
    void setRestart(MatchEventType type, std::uint8_t team, const math::Vec3& spot,
                    std::vector<MatchEvent>& events);
    // Law 9 (G5.2): the ball over a line — play stops, the call comes.
    bool crossedLine(std::vector<MatchEvent>& events);
    void hitWoodwork(const math::Vec3& from);   // Law 1/10 (mig 5382): the ball off a post or the bar this tick
    void ballOut(bool end_line);
    void tickBallOut(std::vector<MatchEvent>& events);
    void touchedBy(std::uint8_t team, bool deflection, std::uint8_t kind = 0);
    void tickClock(std::vector<MatchEvent>& events);
    void tickStoppage(std::vector<MatchEvent>& events);   // §8.250 the referee stops play (Law 5/8)

    std::vector<PlayerState> players_;
    std::vector<MoveIntent>  intents_;
    std::vector<Action>      actions_;
    std::vector<std::uint8_t> carry_m_;   // latched with the action (G4.48)
    std::vector<math::Vec2> aim_;          // latched with the action (G5.29)
    std::vector<std::uint8_t> has_aim_;
    std::vector<math::Fixed64> aim_z_;   // G5.37: an aimed shot's height at its aim point
    std::vector<std::uint8_t> first_time_; // latched with the action (G4.95)
    std::vector<std::uint8_t> die_;        // latched with the action (G5.57)
    std::vector<std::uint16_t> tq_scale_;  // R3: latched with the action — the kick's technique error scale (×1000; 1000 = ×1)
    std::vector<std::uint8_t> pass_to_;   // latched with the action (G4.81)
    std::vector<bool>        keeper_;
    Locomotion loco_;
    BallFlight ball_flight_;
    math::Fixed64 arrive_short_ = kPassArriveSpeed, arrive_full_m_ = math::Fixed64::fromInt(15);   // G5.232
    math::Fixed64 arrive_x_ = math::Fixed64::one();   // R3 lever test: physics.pass.arrive_x — every ground pass's arrival pace ×
    math::Fixed64 foul_p_area_{};   // G5.40: the share of challenges in his own area that are fouls (Law 14)
    math::Fixed64 keeper_reach_ = kKeeperReach;
    math::Fixed64 keeper_shot_reach_{};
    std::vector<Body> bodies_;
    std::vector<FootState> feet_;   // G5.77: presentation + the contact gate (not hashed: the motion it gates is)
    Footsteps steps_;
    // G5.3: who heads it, or -1. Fills `duel` when both teams went up for it.
    int aerialWinner(bool& duel) const;
    mutable std::uint8_t duel_loser_ = 0xFF;   // the last duel's loser, for the action log (record only)
    void headIt(SlotIndex slot, bool duel);
    bool headRangeOfGoal(std::uint8_t team) const;
    bool headRangeOfOwn(std::uint8_t team) const;
    math::Fixed64 aerial_radius_{}, aerial_min_z_{}, aerial_duel_slope_{}, aerial_goal_range_{}, aerial_own_range_{};
    std::uint8_t fk_taker_ = 0xFF; std::uint64_t fk_tick_ = 0;   // G5.182 (§8.288): the free kick's taker and his spell's first tick
    math::Fixed64 aerial_clear_up_{}, aerial_clear_behind_[2][2]{};
    math::Fixed64 aerial_pass_share_[5][2]{}, aerial_pass_err_{}, aerial_pass_err_duel_{}, aerial_pass_reach_{}, aerial_clear_range_{};   // G5.181 (§8.287): a headed pass's share by spot, aim error, reach   // G5.180 (§8.286): a headed clearance's pull upfield; its glance behind [0-6 / 6-18 m][inside / wide the box]
    math::Fixed64 block_out_[4]{};   // G5.244 (§8.350): a blocked pass leaves toward the nearer touchline at this share, by the block's m off it 0-5 / 5-10 / 10-20 / 20+ (0 = a coin)
    math::Fixed64 aerial_goal_speed_{}, aerial_clear_speed_{}, aerial_nod_keep_{}, aerial_goal_err_{}, aerial_goal_err_duel_{}, aerial_clear_err_{}, clear_err_{}, block_turn_{}, block_keep_{};
    math::Fixed64 react_body_m_{};   // G5.200 (§8.306): the body's reach to a kick inside his reaction (0 = kPlayerRadius)
    int aerial_duels_ = 0, aerial_lone_ = 0, headers_at_goal_[2] = {}, headers_clear_[2] = {}, headers_pass_[2] = {}, body_blocks_[2] = {};
    BallState ball_;
    Pitch pitch_;
    math::Fixed64 half_x_{}, half_y_{};   // pitch_.halfX() / halfY(), held for the hot paths
    Clock clock_;

    // Match structure (G3.3). match_clock_ resets at full time (perpetual
    // sandbox); kickoff_team_ alternates per period and per full match.
    std::uint8_t  score_[2] = {0, 0};
    std::uint8_t  period_ = 1;
    std::uint32_t match_clock_ = 0;
    std::uint32_t half_length_ticks_ = 0;
    std::uint8_t  kickoff_team_ = 0;
    std::uint8_t  restart_team_ = 0xFF;   // 0xFF = live ball
    MatchEventType restart_kind_ = MatchEventType::Kickoff;   // G5.2
    math::Vec3    restart_spot_{};
    std::uint64_t restart_ready_tick_ = 0;
    std::uint8_t  out_stage_ = 0;
    bool          out_end_line_ = false;
    math::Vec2    out_crossed_{};
    std::uint64_t out_tick_ = 0, out_due_tick_ = 0;
    // The last touch off a man (G5.2): whose it was before, where, when.
    std::uint8_t  deflected_from_ = 0xFF;
    math::Vec2    deflected_at_{};
    std::uint64_t deflected_tick_ = 0;
    std::uint8_t  deflected_kind_ = 0, deflected_team_ = 0xFF;   // G5.264: 1 tackle, 2 keeper parry out, 3 keeper spill, 4 outfield loose touch, 5 body block, 6 duel header (harness)
    OutCall       last_out_{};
    std::uint32_t wrong_out_ = 0;
    std::uint8_t  box_clear_team_ = 0xFF; // goal kick: kept out of the box
    std::uint8_t  last_touch_team_ = 0;
    // Offside (G4.8): armed at every kick — flags teammates of the kicker
    // beyond the second-last opponent AND the ball, in the opponent half.
    // First same-team touch by a flagged player = whistle. Cleared by any
    // opponent touch, dead ball, or goal.
    std::uint32_t offside_mask_ = 0;
    std::uint32_t called_mask_ = 0;      // the assistant's flags (G4.88)
    std::uint8_t  offside_team_ = 0xFF;  // kicking team while armed
    Officials     officials_;
    OffsideCall   last_call_;
    std::uint32_t wrong_whistles_ = 0, missed_offsides_ = 0;
    std::uint8_t  losing_team_ = 0xFF;
    std::uint64_t turnover_tick_ = 0;
    std::uint64_t owned_at_tick_ = 0;
    std::uint8_t bad_touch_slot_ = 0xFF;
    std::uint64_t bad_touch_tick_ = 0;
    std::uint64_t flight_tick_ = 0;
    bool keeper_shots_only_ = false;   // 12/01 physics.keeper.shots_only
    bool strike_at_goal_ = false;      // 12/01: the ball in flight was struck at goal (a shot or a header at goal)
    math::Fixed64 keeper_catch_z_{};   // 12/01 physics.keeper.catch_z_m (0 = kKeeperReachZ)
    std::uint64_t shot_flight_tick_ = ~std::uint64_t{0};   // G5.163: the flight_tick_ of the last shot
    // G5.192 (§8.298): a keeper's save of a shot he would hold is parried at parry_share (StatsBomb PL 15/16: 60% of
    // saves not held), parry_out_share of those pushed behind (touched out 22.8% of saves); 0 = off.
    math::Fixed64 keeper_parry_share_{}, keeper_parry_out_{};
    bool block_turn_real_ = false; math::Fixed64 block_turn_p_[2][4]{};   // G5.163 (§8.269)
    void deflectOffBody(SlotIndex blocker);   // G5.165: the body block, from the sweep or a ball he hadn't reacted to
    bool block_was_shot_ = false;
    bool react_reach_ = false; std::uint64_t kick_tick_ = ~std::uint64_t{0};   // G5.165 (§8.271)
    std::uint64_t pass_kick_tick_ = ~std::uint64_t{0}; math::Vec2 pass_kick_pos_{}; ChargeDiag charge_{}; std::array<math::Fixed64, 32> pass_kick_y_{}; int pass_kick_act_ = 0, pass_kick_pressed_ = 0;   // G5.165
    static constexpr std::uint64_t kNoTick = ~std::uint64_t{0};
    std::uint64_t block_tick_ = kNoTick, block_unread_ticks_ = 0;   // no block yet: no window (G5.165 fix — was 0: the first 0.5 s of a match unplayable)   // G5.164 (§8.270): the last body block; how long its ball is unread
    std::uint64_t control_until_tick_ = 0;
    std::uint64_t hold_until_tick_ = 0;       // G5.4: unpressed, he keeps it until here
    bool carry_pace_on_ = false;
    bool carry_pace_pooled_ = false;   // §8.239
    math::Fixed64 carry_pace_free_m_{};   // §8.239              // G5.131 (§8.232): his pace for the spell, drawn at the receipt
    math::Fixed64 carry_pace_{};              // m/s; 0 = carry_share as before
    math::Fixed64 carry_pace_gain_{};
    math::Fixed64 carry_pace_own3_{}, carry_pace_own_mid_{};   // G5.225 (§8.331): his drawn pace x this within 35 m / 35-52.5 m of his own goal line (0 or 1 = off)
    math::Fixed64 carryShare(SlotIndex slot) const;
    bool hold_on_ = false;
    // G5.126 (§8.227): the hold's one-touch slice is played first time — no control touch, the plant
    // already made (real one-touch releases 21-61% of receipts by zone; ours, waiting out a 0.35 s +
    // 25 ms per m/s control touch, under 5%). The slot and the owned tick it was drawn for.
    bool one_touch_first_ = true;
    SlotIndex one_touch_slot_ = 0xFF;
    std::uint64_t one_touch_at_ = 0;
    // G5.78 (§8.179): dribble touches. By the carrier's speed band 0-1 … 7+ m/s: the ball's gap
    // ahead of him when he touches it (DFL carries' p25) and how far it runs out before he reaches
    // it again (median farthest-ahead between touches), m — benchmarks_tracking_carry.py.
    bool dribble_on_ = true;
    math::Fixed64 dribble_touch_[8] = {math::Fixed64::fromFraction(3, 100), math::Fixed64::fromFraction(3, 100), math::Fixed64::fromFraction(23, 100),
                                       math::Fixed64::fromFraction(35, 100), math::Fixed64::fromFraction(41, 100), math::Fixed64::fromFraction(49, 100),
                                       math::Fixed64::fromFraction(55, 100), math::Fixed64::fromFraction(60, 100)};
    math::Fixed64 dribble_peak_[8] = {math::Fixed64::fromFraction(45, 100), math::Fixed64::fromFraction(57, 100), math::Fixed64::fromFraction(62, 100),
                                      math::Fixed64::fromFraction(72, 100), math::Fixed64::fromFraction(79, 100), math::Fixed64::fromFraction(82, 100),
                                      math::Fixed64::fromFraction(88, 100), math::Fixed64::fromFraction(95, 100)};
    std::uint64_t last_touch_tick_ = 0;
    std::uint32_t dribble_touches_ = 0, dribble_lost_ = 0, steals_ = 0, press_err_n_ = 0;
    bool press_err_on_ = false;   // G5.258 (§8.364): the dribble touch under pressure
    math::Fixed64 press_err_[3]{}, press_err_m_{}, press_err_rad_{}, press_err_heavy_{}, press_err_min_{};
    bool nick_on_ = false;   // G5.259 (§8.365): dispossessed by angle
    math::Fixed64 nick_[3]{}, nick_m_{};
    int steal_front_ticks_ = 0;   // G5.260 trial (§8.366): touch-tight from the front, ticks; 0 = kStealTicks
    math::Fixed64 tackle_clean_ = math::Fixed64::fromFraction(7, 10);   // G5.261 (§8.367): won tackles he comes away with; the rest squirt loose
    math::Fixed64 dead_pace_{};   // G5.263 (§8.369): a held restart's walking pace cap, m/s; 0 = off
    bool tackle_no_touch_ = false;   // G5.261 (§8.367): men recovering from a tackle can't take the loose ball
    math::Fixed64 tackle_away_{};   // G5.261 (§8.367): share of squirts sent away from the tackler's side; 0 = by noise
    math::Fixed64 tackle_poke_ = kTacklePokeSpeed;   // G5.261 (§8.367): the squirt's pace, m/s
    std::uint32_t nick_n_ = 0;
    CarryDiag carry_diag_;
    // G5.79 (§8.180)
    struct PendingKick {
        SlotIndex slot = 0xFF; Action act = Action::None; std::uint8_t carry_m = 0, pass_to = 0xFF, first_time = 0, die = 0, has_aim = 0, foot = 0;
        math::Vec2 aim{}; math::Fixed64 aim_z{}; std::uint64_t since = 0, until = 0;
        math::Vec2 mate_at{};   // where his intended receiver stood when he asked (he re-reads him as he strikes)
        std::uint16_t tq_scale = 1000;   // R3
    } pend_;
    bool kicks_on_ = true, last_kick_weak_ = false, first_touch_on_ = false;   // first_touch: G5.80, off (§8.181)
    std::uint32_t first_touches_ = 0;
    // G5.81 (§8.182): the first touch waits one tick for his carrier orders (OnBall), so it goes
    // where his next action wants it, not where "meet the pass" was taking him. physics.first_touch.defer.
    bool touch_defer_ = true, touch_body_ = true;   // body: the gap from where his body will be (§8.182)
    SlotIndex touch_due_ = 0xFF;
    std::uint64_t touch_due_owned_ = 0;
    math::Fixed64 kick_reach_ = math::Fixed64::one(), weak_deg_ = math::Fixed64::fromInt(3);
    std::int32_t kick_wait_max_ = 15;
    std::vector<std::uint8_t> strong_, kick_foot_, kick_kind_;
    std::vector<math::Fixed64> weakp_;
    std::uint32_t kicks_waited_ = 0, kick_wait_ticks_ = 0, kicks_cancelled_ = 0, last_kick_wait_ = 0;
    void assignFeet();
    void firstTouch(SlotIndex slot);   // G5.80
    void playFirstTouch(SlotIndex slot);   // G5.81: the touch itself
    std::uint8_t chooseFoot(SlotIndex s) const;
    // pressed (an opponent within 3 m of him): the real ball sits this much closer (DFL free − pressed median), m
    math::Fixed64 dribble_press_[8] = {math::Fixed64::fromFraction(21, 100), math::Fixed64::fromFraction(21, 100), math::Fixed64::fromFraction(18, 100),
                                       math::Fixed64::fromFraction(13, 100), math::Fixed64::fromFraction(9, 100), math::Fixed64::fromFraction(5, 100),
                                       math::Fixed64::fromFraction(2, 100), math::Fixed64::fromFraction(7, 100)};
    math::Fixed64 hold_under1_, hold_under2_, hold_under4_, hold_press_m_, cut_share_, carry_share_, stretch_m_;
    math::Fixed64 foul_p_[3]{}, foul_adv_{}, fk_dead_lo_{}, fk_dead_hi_{}, ko_dead_lo_{}, ko_dead_hi_{}, out_dead_lo_[3]{}, out_dead_hi_[3]{}, control_r_{}, stop_per_tick_{}, stop_lo_{}, stop_hi_{}, added_share_{};
    // Law 7.4 (mig 5378): a penalty kicked and not yet completed — no one else has touched it, it has not gone
    // out or in, it is still moving. The half does not end while one is awarded or open.
    bool penalty_open_ = false;
    int attack_[2] = {+1, -1};    // Law 8.1: home attacks +x in the first half
    bool change_ends_ = true;
    void changeEnds();            // Law 8.1: the ends swapped, every man where he would come back out
    SlotIndex drop_for_ = 0xFF;                 // Law 8.2: whom the dropped ball is for
    math::Fixed64 kickoff_m_ = math::Fixed64::fromFraction(915, 100);   // Law 8.1 "law.8.kickoff_distance_m"
    math::Fixed64 woodwork_e_ = math::Fixed64::fromFraction(79, 100);     // physics.ball.woodwork_restitution (mig 5382)
    std::uint32_t woodwork_hits_ = 0, woodwork_shots_ = 0;
    std::uint64_t woodwork_flight_ = ~std::uint64_t{0};   // the flight a shot last hit the frame in (counted once)
    std::uint32_t lost_ticks_ = 0, half_end_ = 0;   // §8.250: this half's time lost to stoppages; this half's end on the match clock (with added time)
    std::uint32_t fouls_[2] = {0, 0};
    // Law 12.4 (mig 5384)
    std::vector<std::uint8_t> cautions_;
    std::vector<bool> sent_off_;
    std::uint32_t yellows_[2] = {0, 0}, second_yellows_[2] = {0, 0}, reds_[2] = {0, 0}, abandoned_ = 0, discipline_ver_ = 0;
    math::Fixed64 card_yellow_p_{}, card_red_p_{};
    int players_min_ = 7;
    bool caution(SlotIndex s, std::vector<MatchEvent>& events);   // true: it was his second — sent off
    void sendOff(SlotIndex s, std::vector<MatchEvent>& events);
    void dismiss(SlotIndex s, std::vector<MatchEvent>& events);
    void clearDiscipline();
    void endMatch(std::vector<MatchEvent>& events);
    std::vector<bool> keeper_at_start_;
    bool match_ended_ = false;
    std::uint32_t deadRoll(math::Fixed64 lo, math::Fixed64 hi, std::uint8_t salt) const;
    math::Fixed64 cut_share_box_{}, box_reach_m_{};   // G5.11: their pass in our box, the share we take
    // G5.18 (§8.115): the drawn hold IS his time on the ball — a one-touch
    // slice, a pressed curve at a receipt with a man within hold_pressed_m,
    // and with hold_strict only a shot (or losing it) ends it early.
    math::Fixed64 hold_one_{}, hold_p_one_{}, hold_p_under1_{}, hold_p_under2_{}, hold_p_under4_{}, hold_pressed_m_{};
    int hold_strict_ = 0;
    // G5.190 (§8.296): a free man in his own end keeps it past his drawn hold until a man closes within free_hold_m
    // (or free_hold_max_s more); 0 = off. Real releases there come pressed (StatsBomb 360), ours on the draw's clock.
    math::Fixed64 free_hold_m_{}, free_hold_own_m_{}, free_hold_max_s_{};
    math::Fixed64 free_hold_q_[5]{};   // G5.191 (§8.297): the trigger drawn a spell on these knots (m at 0/25/50/75/100%); q0 0 = fixed free_hold_m
    void settleControl(SlotIndex slot, math::Fixed64 speed);   // G4.92: no kick before (his control touch)
    math::Fixed64 turnover_ball_x_{};
    std::vector<MatchEvent>* pending_events_ = nullptr;  // tick-scoped
    std::vector<ActionRecord> action_log_;   // R2: this tick's executed actions (cleared each tick)
    void recordTouch(SlotIndex slot, bool ok);   // R2: a receive / interception / save, into action_log_
    std::vector<PlayerSkill>  skill_;
    std::uint64_t match_seed_ = 0;
};

}  // namespace fh::game::core
