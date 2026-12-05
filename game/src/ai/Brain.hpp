// game/src/ai/Brain.hpp
//
// G5.22 (DESIGN §8.120): the brain, rebuilt clean. James 11/5: "we need to
// again purge old stuff and start anew". Everything that decided — the G4
// priority chain, the concept classes, lapses, levels' noise, the call
// system, the look-age model — is gone. What is left here is the façade the
// server and tools drive:
//
//   think()     steps the state machines once a tick ([Buckland]): the team
//               phases (TeamPhase), the team's assignments, each man's state
//               (Players: DefendingBlock + Possession states);
//   ordersFor() his state's orders, then the laws and the body: a restart he
//               takes (G5.2, StatsBomb-sized), the law's distance from theirs,
//               out of their box on a goal kick, a pass named and weighted to
//               its man, brake to arrive (G4.80 + the DFL-fitted shape caps).
//
// Reads (the race, pass safety, chance quality, kick aiming) is what a
// player can predict — physics, kept whole.

#pragma once

#include "ai/DefendingBlock.hpp"
#include "ai/Pieces.hpp"
#include "ai/Formation.hpp"
#include "ai/Orders.hpp"
#include "ai/Players.hpp"
#include "ai/Possession.hpp"
#include "ai/Reads.hpp"
#include "ai/TeamPhase.hpp"

#include <array>
#include "core/ModelParams.hpp"
#include "core/World.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace fh::game::ai {

struct TeamSetup {
    // team[slot] = 0 (home, attacks +x) or 1 (away, attacks -x).
    std::vector<std::uint8_t> team_of_slot;
    static TeamSetup splitHalves(std::uint8_t slot_count);
};

class Brain {
public:
    // Formation specs per team; an invalid/empty spec falls back to the
    // built-in for that team's size (tests and DB-down boots take this path).
    Brain(TeamSetup setup, math::Fixed64 pitch_half_x, math::Fixed64 pitch_half_y,
          FormationSpec home = {}, FormationSpec away = {});
    Brain(const Brain& o);
    Brain& operator=(const Brain& o);

    void setModelParams(const core::ModelParams& p);
    void setMatchSeed(std::uint64_t seed) { match_seed_ = seed; block_.setMatchSeed(seed); }
    // A restart shape (G4.58): while `team`'s dead ball waits, each listed slot
    // holds his mark facing the ball (the taker plays as usual).
    void setRestartShape(std::uint8_t team, std::vector<std::pair<std::uint8_t, math::Vec2>> marks) {
        hold_team_ = team; hold_ = std::move(marks);
    }
    void clearRestartShape() { hold_.clear(); hold_team_ = 0xFF; }

    // The state machines step once a tick — lazily, on the first ordersFor()
    // of a tick, so every driver gets it and later probes only read; a tick
    // that goes backwards (a new match) restarts them.
    void think(const core::World& world) const;
    Phase phaseOf(std::uint8_t team) const { return teams_[team & 1].phase(); }
    // One man's own read of the phase (PlayerAgent::read), and whether the ball has turned and he has not read it yet.
    Phase phaseOfPlayer(core::SlotIndex slot) const { return players_[slot & 31].read.phase(); }
    bool readingTurn(core::SlotIndex slot) const { return players_[slot & 31].read.pending != 0xFF; }
    const PlayerState* stateOf(core::SlotIndex slot) const { return players_[slot & 31].machine.current(); }
    // Orders for ONE slot given the current world (deterministic).
    Orders ordersFor(core::SlotIndex slot, const core::World& world) const;
    // The trainer's label for an outfielder out of possession (Act::None otherwise), from his
    // state and the orders he was just given (docs/tactics-trainer.md step 1).
    Act actOf(core::SlotIndex slot, const core::World& world, const Orders& o) const;

    // A slot's position number (2 RB … 9 striker; 0 = unknown).
    int numberOf(core::SlotIndex slot) const {
        return spec_[setup_.team_of_slot[slot]].positions[index_in_team_[slot]].number;
    }
    // A slot's role as the brain plays it (formation role name first, then number).
    const Possession& possession() const { return poss_; }
    const std::vector<std::uint8_t>& teamOfSlot() const { return setup_.team_of_slot; }   // the harness reads the line jobs (§8.150)
    Role roleOf(core::SlotIndex slot) const { return slot < role_of_slot_.size() ? role_of_slot_[slot] : Role::DM; }
    using FlightRead = Reads::FlightRead;
    const FlightRead& flightRead(const core::World& world) const { return reads_.flightRead(world); }
    const Reads& reads() const { return reads_; }
    // His direct opponent right now (a slot), or -1: the spare man, a keeper, or his side has the ball.
    int directOpponent(core::SlotIndex slot) const { return block_.opponents().of(slot); }
    concepts::PairHow directHow(core::SlotIndex slot) const { return block_.opponents().how(slot); }
    // His pressing-distance read (ai/concepts/PressingDistance): his reach against the gap to his man.
    const concepts::PressReach& pressReach(core::SlotIndex slot) const { return block_.pressDistance().of(slot); }
    // Cover shadows (ai/concepts/CoverShadow): the opponents he hides from the ball (a bit a slot), and
    // the receiver his side's presser should hide (-1 none).
    std::uint32_t hiddenBy(core::SlotIndex slot) const { return block_.shadows().hiddenBy(slot); }
    int shadowScreen(std::uint8_t team) const { return block_.shadows().screen(team); }
    math::Fixed64 shadowBodyM() const { return block_.shadows().params().body_m; }
    // The concept machines (ai/concepts/Machines): one player's machine, for the MACHINES frame.
    const concepts::MachineState& machineOf(core::SlotIndex slot, concepts::MachineId m) const { return block_.machines().of(slot, m); }
    // Slice 3 (ai/Pieces.hpp): the pieces a man holds out of possession — everyone starts with today's engine.
    const PieceBook& piecesOf(core::SlotIndex slot) const { return books_[slot & 31]; }
    void setPieces(core::SlotIndex slot, const PieceBook& b) { books_[slot & 31] = b; }
    const DefendingBlock& block() const { return block_; }   // harness probe: who chases / contests / presses (§8.257)
    int restartTaker(const core::World& world, std::uint8_t team) const;
    // Harness probe: the target his state gave him this tick.
    math::Vec2 debugAnchor(core::SlotIndex slot) const { return dbg_anchor_[slot & 31]; }

private:
    PlayerView viewOf(core::SlotIndex slot, const core::World& world) const;
    bool actAs(const ActingState* st, core::SlotIndex slot, const core::World& world, Orders& o) const;
    bool takeRestart(core::SlotIndex slot, const core::World& world, Orders& out) const;
    bool playThrow(core::SlotIndex slot, const core::World& world, Orders& out) const;
    bool playCorner(core::SlotIndex slot, const core::World& world, Orders& out) const;
    bool playFreeKick(core::SlotIndex slot, const core::World& world, Orders& out) const;   // G5.182 (§8.288)
    bool fkIntoBox(const core::World& world) const;   // G5.183: the free kick's into-the-box roll, made once at the award (its spot)
    bool setPieceShape(core::SlotIndex slot, const core::World& world, Orders& out) const;   // G5.183 (§8.289)
    void buildSetPieceShape(const core::World& world, std::uint8_t rt, int taker, bool corner, math::Fixed64 d) const;
    bool boxDelivery(core::SlotIndex slot, const core::World& world, Orders& out, math::Fixed64 end, math::Vec2 from) const;
    bool playPenalty(core::SlotIndex slot, const core::World& world, Orders& out) const;
    void penaltyPlaces(core::SlotIndex slot, const core::World& world, Orders& o) const;
    void stayOnside(core::SlotIndex slot, const core::World& world, Orders& o) const;   // mig 5113
    void keepLawDistance(core::SlotIndex slot, const core::World& world, Orders& o) const;
    void outOfTheirBox(core::SlotIndex slot, const core::World& world, Orders& o) const;
    void intoTheLane(core::SlotIndex slot, const core::World& world, Orders& o) const;   // G5.197 (§8.303)
    void namePass(core::SlotIndex slot, const core::World& world, Orders& o) const;
    math::Vec2 blockLead(core::SlotIndex slot, const core::World& world, const Orders& o) const;
    void capAcross(core::SlotIndex slot, const core::World& world, Orders& o) const;
    bool inDanger(core::SlotIndex slot, const core::World& world) const;
    bool lineRun(core::SlotIndex slot, const core::World& world, const Orders& o) const;   // G5.94 (§8.195)
    bool ourBall(core::SlotIndex slot, const core::World& world) const;   // G5.95 (§8.196)
    void brakeToArrive(core::SlotIndex slot, const core::World& world, Orders& o, math::Vec2 lead = {}) const;
    void wingBack(const FormationSpec::Pos& mine, PlayerView& v) const;
    math::Fixed64 acrossDef(const math::Vec2& base, const PlayerView& v) const;
    math::Fixed64 slideY(const math::Vec2& base, math::Fixed64 ball_y, math::Fixed64 shift, math::Fixed64 cap) const;

    TeamSetup setup_;
    math::Fixed64 half_x_, half_y_;
    mutable FormationSpec spec_[2];   // base.y as world y for the end each side attacks now (think follows the ends)
    mutable int spec_attack_[2] = {+1, -1};   // Law 8.1: the attack sign each spec_ is turned for
    std::vector<std::uint8_t> index_in_team_;
    std::uint64_t match_seed_ = 0;

    // The machines and what they read.
    Reads reads_;
    mutable DefendingBlock block_{};
    std::array<PieceBook, 32> books_ = [] { std::array<PieceBook, 32> a; for (auto& b : a) b = PieceBook::engineDefault(); return a; }();
    mutable Possession poss_{};
    std::vector<Role> role_of_slot_;
    std::vector<std::uint8_t> lone_of_slot_;   // G5.120: the only outfielder of his in-possession role in his side
    PhaseParams phase_params_{};
    std::uint32_t player_react_ticks_ = 0, player_per_10m_ticks_ = 0;   // his own read on top (PlayerAgent::read)
    // G5.265 (§8.371) seeing the turnover (owner 11/27: "different players will come to conclusions at different
    // times"): with physics.phase.see_turnover on, his read only turns once he NOTICES — the ball in his field of
    // view, within feel_m of it, or a call from a mate within call_m who has read it call_delay already — then his
    // reaction; never noticed, he reads it unnoticed_max after it turned. Off (no row) = the read as before.
    bool see_turn_ = false;
    bool shape_by_read_ = false;   // 11/28 Pass 2: physics.shape.by_read — his shape pace by his own read (Shape drives)
    bool byRead(core::SlotIndex slot, bool truth) const;
    void stayUpDecide(core::SlotIndex slot, const core::World& world, std::uint64_t now) const;   // 12/04 slice 3
    void stayUpEnd(core::SlotIndex slot, const core::World& world) const;
    std::uint32_t see_react_ticks_ = 0, call_delay_ticks_ = 0, unnoticed_max_ticks_ = 0;
    math::Fixed64 call_m_{}, feel_m_{}, fov_cos_{};
    // 12/04 the fast tail: his reaction × (1 + spread·u + man·v), u per turn, v per man (detNoise ch 140 / 141); 0 = off.
    math::Fixed64 see_react_spread_{}, see_react_man_{};
    math::Fixed64 tau_danger_{};   // 12/04: physics.body.shape_tau_danger_s — the danger zone's own easing (0 = sprint as before)
    mutable std::array<std::uint64_t, 32> noticed_at_{};    // tick he noticed the turn he is reading (0 = not yet)
    mutable std::array<std::uint64_t, 32> read_since_{};    // tick his read last changed side
    mutable std::array<std::uint8_t, 32> read_side_{};      // the side his read had then
    mutable TeamAgent teams_[2];
    mutable PlayerAgent players_[32];
    mutable std::uint64_t think_tick_ = ~0ull;
    mutable math::Vec2 dbg_anchor_[32]{};

    // Restarts (G5.2, mig 922: StatsBomb PL 2015/16 throws and corners).
    struct RestartPlay {
        std::int32_t throw_look_ticks = 30, throw_wait_ticks = 120, corner_look_ticks = 45, keeper_wait_ticks = 90;
        math::Fixed64 throw_min_m = math::Fixed64::fromInt(4), throw_room_m = math::Fixed64::fromInt(10),
                      throw_free_m = math::Fixed64::fromInt(3), throw_gain = math::Fixed64::fromFraction(3, 10),
                      keeper_long_m = math::Fixed64::fromInt(55), throw_law_m = math::Fixed64::fromInt(2),
                      kick_law_m = math::Fixed64::fromFraction(915, 100),
                      drop_law_m = math::Fixed64::fromInt(4),   // Law 8.2 "law.8.dropped_ball_distance_m" (mig 5380)
                      kickoff_law_m = math::Fixed64::fromFraction(915, 100);   // Law 8.1 "law.8.kickoff_distance_m"
        math::Fixed64 fk_box[4][2]{};   // G5.182 (§8.288): a free kick's share delivered into their box [0-25 / 25-35 / 35-52 / 52+ m off their line][inside / wide]
        bool set_shape = true;   // G5.183 (§8.289): physics.restart.set_shape (0 = off)
        bool fk_stand = true;    // G5.184 (§8.290): physics.restart.fk_stand — the free-kick taker stands over it (0 = off)
    } restart_play_;
    bool contest_full_ = false;   // §8.256: the contester of their high ball runs flat out
    bool contest_brake_ = false;   // §8.258: ... braked to arrive on the spot
    std::uint8_t hold_team_ = 0xFF;
    std::vector<std::pair<std::uint8_t, math::Vec2>> hold_;
    // G5.183 (§8.289): the set-piece shape of a corner / a free kick going into the box — both sides, one assignment a restart
    struct SetPieceShape { std::uint64_t key = ~0ull; std::uint8_t has[32]{}; math::Vec2 at[32]{}; };
    mutable SetPieceShape sps_{};

    // The body (G4.80 brake to arrive; G5.5 / G5.10 / G5.14 shape caps, DFL-fitted).
    math::Fixed64 arrive_decel_ = math::Fixed64::fromFraction(9, 2);
    math::Fixed64 arrive_through_ = math::Fixed64::fromInt(3);
    math::Fixed64 track_ball_m_ = math::Fixed64::fromInt(3);   // physics.receive.track_m (G5.58)
    math::Fixed64 shape_tau_{}, shape_tau_ours_{}, shape_max_{}, defend_max_{}, shape_danger_{}, tau_back_{}, wb_tuck_y_{};
    math::Fixed64 onside_m_{};   // mig 5113: physics.shape.onside_m — our ball, his spot kept this far onside (0 = off)
    math::Fixed64 run_max_{}, run_zone_{}, run_tgap_{}, run_tau_{}, shift_fwd_max_{}, fwd_back_max_{}; int fwd_back_roles_ = 56;   // G5.94 (§8.195): a run at their line, not a shape shift (run_max 0 = off)
    math::Fixed64 hold_walk_m_{}, hold_walk_mps_ = math::Fixed64::fromFraction(3, 2), hold_walk_far_m_{};   // G5.137 (§8.240): our ball, near his spot, ball not going forward: walk (0 = off)
    bool carry_keep_ = true;   // G5.127 (§8.228): leading a pass, the man on the ball keeps his carry — namePass re-aims the kick, not his feet
    std::int64_t shape_danger_sprint_ = 0;
    // G5.197 (§8.303): their carrier within lane_range_m of our goal centre — a holder / marker goal-side of him within
    // lane_m of the ball-goal line steps onto it ("get in line of the shot"); 0 = off.
    math::Fixed64 lane_m_{}, lane_range_m_{};
    // Across (G5.7): his base's y plus the ball's y × shift, capped.
    math::Fixed64 theirs_shift_y_{}, theirs_cap_y_{}, ours_shift_y_{}, ours_cap_y_{};
    math::Fixed64 trainer_recover_m_ = math::Fixed64::fromInt(5);
};

}  // namespace fh::game::ai
