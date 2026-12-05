// game/src/ai/Brain.cpp — the brain's façade (G5.22, DESIGN §8.120): the state
// machines' step, and orders = his state's, then the laws and the body.
#include "ai/Brain.hpp"

#include "ai/Steering.hpp"
#include "core/Ball.hpp"
#include "core/PlayerSkill.hpp"
#include "math/FixedMath.hpp"

#include <algorithm>
#include "taxonomy/Behaviour.hpp"

namespace fh::game::ai {

using core::Action;
using core::SlotIndex;
using core::World;
using math::Fixed64;
using math::Vec2;
using math::Vec3;

namespace {
const Fixed64 kPressureRadius = Fixed64::fromFraction(5, 2);  // 2.5 m: a man on him
}  // namespace

TeamSetup TeamSetup::splitHalves(std::uint8_t slot_count) {
    TeamSetup s;
    s.team_of_slot.resize(slot_count);
    const std::uint8_t half = slot_count / 2;
    for (std::uint8_t i = 0; i < slot_count; ++i)
        s.team_of_slot[i] = i < half ? 0 : 1;
    return s;
}

Brain::Brain(TeamSetup setup, Fixed64 pitch_half_x, Fixed64 pitch_half_y, FormationSpec home, FormationSpec away)
    : setup_{std::move(setup)}, half_x_{pitch_half_x}, half_y_{pitch_half_y},
      reads_{nullptr, pitch_half_x, pitch_half_y} {
    reads_.bind(&setup_.team_of_slot);
    const auto n = setup_.team_of_slot.size();
    index_in_team_.resize(n);
    std::uint8_t count[2] = {0, 0};
    for (std::size_t i = 0; i < n; ++i) index_in_team_[i] = count[setup_.team_of_slot[i]]++;
    spec_[0] = home.valid(count[0]) ? std::move(home) : builtinFormation(count[0]);
    spec_[1] = away.valid(count[1]) ? std::move(away) : builtinFormation(count[1]);
    // G5.68 (§8.169): a formation's base.y is across the pitch as the side attacks
    // (club board x: left → right, mapClubPosition). Home attacks +x, so its left is
    // -y (three.js z = y); away attacks -x, so its left is +y — its shape is the home
    // shape turned 180°, y mirrored as well as x. Every spot reads base.y as world y,
    // so the away side's is mirrored once here. Unmirrored, the away side played as a
    // reflection: its right-back on its own left, against our right-back (found by the
    // trainer's copy to the board, footballhome-3c).
    for (auto& p : spec_[1].positions) p.base.y = -p.base.y;
    role_of_slot_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& pos = spec_[setup_.team_of_slot[i]].positions[index_in_team_[i]];
        role_of_slot_[i] = roleOfSlot(pos.role, pos.number);
        block_.setNumber(i, pos.number);   // mig 5090: the plan's methods name their men by number
    }
    // G5.120: lone by role with the ball (a wing-back is wide); keepers aren't anyone's mate here.
    lone_of_slot_.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& pi = spec_[setup_.team_of_slot[i]].positions[index_in_team_[i]];
        if (pi.keeper) continue;
        const Role ri = pi.role == "wing-back" ? Role::Wide : role_of_slot_[i];
        int same = 0;
        for (std::size_t j = 0; j < n; ++j) {
            if (setup_.team_of_slot[j] != setup_.team_of_slot[i]) continue;
            const auto& pj = spec_[setup_.team_of_slot[j]].positions[index_in_team_[j]];
            if (pj.keeper) continue;
            same += (pj.role == "wing-back" ? Role::Wide : role_of_slot_[j]) == ri;
        }
        lone_of_slot_[i] = same == 1;
    }
}

Brain::Brain(const Brain& o)
    : setup_(o.setup_), half_x_(o.half_x_), half_y_(o.half_y_), index_in_team_(o.index_in_team_),
      match_seed_(o.match_seed_), reads_(o.reads_), block_(o.block_), poss_(o.poss_), role_of_slot_(o.role_of_slot_), lone_of_slot_(o.lone_of_slot_), phase_params_(o.phase_params_),
      think_tick_(o.think_tick_), restart_play_(o.restart_play_), hold_team_(o.hold_team_), hold_(o.hold_), sps_(o.sps_),
      arrive_decel_(o.arrive_decel_), arrive_through_(o.arrive_through_), shape_tau_(o.shape_tau_),
      shape_tau_ours_(o.shape_tau_ours_), shape_max_(o.shape_max_), defend_max_(o.defend_max_),
      shape_danger_(o.shape_danger_), wb_tuck_y_(o.wb_tuck_y_), tau_back_(o.tau_back_), run_max_(o.run_max_), run_zone_(o.run_zone_), run_tgap_(o.run_tgap_), run_tau_(o.run_tau_), shift_fwd_max_(o.shift_fwd_max_), fwd_back_max_(o.fwd_back_max_), fwd_back_roles_(o.fwd_back_roles_), shape_danger_sprint_(o.shape_danger_sprint_), theirs_shift_y_(o.theirs_shift_y_), hold_walk_m_(o.hold_walk_m_), hold_walk_mps_(o.hold_walk_mps_), hold_walk_far_m_(o.hold_walk_far_m_),
      theirs_cap_y_(o.theirs_cap_y_), ours_shift_y_(o.ours_shift_y_), ours_cap_y_(o.ours_cap_y_), trainer_recover_m_(o.trainer_recover_m_) {
    contest_full_ = o.contest_full_; contest_brake_ = o.contest_brake_;
    spec_[0] = o.spec_[0]; spec_[1] = o.spec_[1];
    for (int i = 0; i < 2; ++i) teams_[i] = o.teams_[i];
    for (int i = 0; i < 32; ++i) { players_[i] = o.players_[i]; dbg_anchor_[i] = o.dbg_anchor_[i]; }
    books_ = o.books_;
    reads_.bind(&setup_.team_of_slot);
}

Brain& Brain::operator=(const Brain& o) {
    if (this != &o) { this->~Brain(); new (this) Brain(o); }
    return *this;
}

void Brain::setModelParams(const core::ModelParams& p) {
    onside_m_ = p.fixed("physics.shape.onside_m", 0);   // mig 5113 (no row = off: the fitted sim unchanged)
    block_.opponents().configure(p);   // direct opponents: the number pairs (game_direct_opponents)
    {   // G5.182 (§8.288): StatsBomb PL 15/16 free kicks into the box by spot (benchmarks in match_main FREE KICKS line); 0-25 m
        // central left to the on-ball choice (real 75% shots)
        static const int kB[4][2] = {{0, 864}, {576, 711}, {312, 281}, {54, 71}};
        static const char* const kN[4] = {"25", "35", "52", "far"};
        for (int a = 0; a < 4; ++a) for (int w = 0; w < 2; ++w)
            restart_play_.fk_box[a][w] = p.fixed(std::string("physics.restart.fk_box_") + kN[a] + (w ? "_wide" : "_inside"), kB[a][w]);
        restart_play_.set_shape = p.fixed("physics.restart.set_shape", 1000).raw != 0;
        restart_play_.fk_stand = p.fixed("physics.restart.fk_stand", 1000).raw != 0;
    }
    reads_.configure(p);
    block_.configure(p);
    poss_.configure(p);
    auto ticks = [&](const char* key, std::int64_t milli) {
        return static_cast<std::int32_t>((p.fixed(key, milli) * Fixed64::fromInt(core::kTickRate)).raw >> Fixed64::FRAC_BITS);
    };
    phase_params_.transition_ticks = static_cast<std::uint32_t>(ticks("physics.phase.transition_s", 6000));
    phase_params_.min_dwell_ticks = static_cast<std::uint32_t>(ticks("physics.phase.min_dwell_s", 300));
    player_react_ticks_ = static_cast<std::uint32_t>(std::max<std::int32_t>(0, ticks("physics.phase.player_react_s", 0)));
    player_per_10m_ticks_ = static_cast<std::uint32_t>(std::max<std::int32_t>(0, ticks("physics.phase.player_per_10m_s", 0)));
    see_turn_ = p.fixed("physics.phase.see_turnover", 0).raw != 0;
    shape_by_read_ = p.fixed("physics.shape.by_read", 0).raw != 0;   // 11/28 Pass 2: Shape drives his pace by his own read
    see_react_ticks_ = static_cast<std::uint32_t>(std::max<std::int32_t>(0, ticks("physics.phase.see_react_s", 250)));
    call_delay_ticks_ = static_cast<std::uint32_t>(std::max<std::int32_t>(0, ticks("physics.phase.call_delay_s", 500)));
    unnoticed_max_ticks_ = static_cast<std::uint32_t>(std::max<std::int32_t>(1, ticks("physics.phase.unnoticed_max_s", 3000)));
    call_m_ = p.fixed("physics.phase.call_m", 20000);
    feel_m_ = p.fixed("physics.phase.feel_m", 3000);
    fov_cos_ = p.fixed("physics.phase.fov_cos", -170);
    see_react_spread_ = p.fixed("physics.phase.see_react_spread", 0);   // 12/04 fast tail: per-turn share of the reaction, ±
    see_react_man_ = p.fixed("physics.phase.see_react_man", 0);         // 12/04 fast tail: per-man share of the reaction, ±
    restart_play_.throw_look_ticks = ticks("physics.restart.throw_look_s", 1000);
    restart_play_.throw_wait_ticks = ticks("physics.restart.throw_wait_s", 4000);
    restart_play_.corner_look_ticks = ticks("physics.restart.corner_look_s", 1500);
    restart_play_.keeper_wait_ticks = ticks("physics.restart.keeper_wait_s", 3000);
    restart_play_.throw_min_m = p.fixed("physics.restart.throw_min_m", 4000);
    restart_play_.throw_room_m = p.fixed("physics.restart.throw_room_m", 10000);
    restart_play_.throw_free_m = p.fixed("physics.restart.throw_free_m", 3000);
    restart_play_.throw_gain = p.fixed("physics.restart.throw_gain", 300);
    restart_play_.keeper_long_m = p.fixed("physics.restart.keeper_long_m", 55000);
    restart_play_.throw_law_m = p.fixed("physics.restart.throw_law_m", 2000);
    restart_play_.kick_law_m = p.fixed("physics.restart.kick_law_m", 9150);
    restart_play_.drop_law_m = p.fixed("law.8.dropped_ball_distance_m", 4000);   // Law 8.2 (mig 5380)
    restart_play_.kickoff_law_m = p.fixed("law.8.kickoff_distance_m", 9150);    // Law 8.1 (mig 5380)
    contest_full_ = p.fixed("physics.block.contest_full_pace", 1000).raw > 0;   // §8.256
    contest_brake_ = p.fixed("physics.block.contest_brake", 1000).raw > 0;   // §8.258
    arrive_decel_ = p.fixed("physics.body.arrive_decel_mps2", 4500);
    arrive_through_ = p.fixed("physics.body.arrive_through_mps", 3000);
    track_ball_m_ = p.fixed("physics.receive.track_m", 3000);   // G5.58: 0 = off
    shape_tau_ = p.fixed("physics.body.shape_tau_s", 0);
    shape_tau_ours_ = p.fixed("physics.body.shape_tau_ours_s", 0);
    shape_max_ = p.fixed("physics.body.shape_max_mps", 0);
    defend_max_ = p.fixed("physics.body.defend_max_mps", 0);
    trainer_recover_m_ = p.fixed("physics.trainer.recover_m", 5000);   // the trainer's "recover goal-side" label [FH]
    shape_danger_ = p.fixed("physics.body.shape_danger_m", 0);
    tau_danger_ = p.fixed("physics.body.shape_tau_danger_s", 0);   // 12/04: 0 = the defending pace in the danger zone, as before
    wb_tuck_y_ = p.fixed("physics.shape.wb_tuck_y", 700);
    tau_back_ = p.fixed("physics.body.shape_tau_back_s", 0);
    run_max_ = p.fixed("physics.run.line_max_mps", 7000);   // G5.94 (§8.195) [FH]: 6 / 7 / 8 the same (the body caps first); 0 = off
    run_zone_ = p.fixed("physics.run.line_zone_m", 12000);  // the real run cut: 0-12 m short of their line
    run_tgap_ = p.fixed("physics.run.line_spot_m", 4000);   // his spot on or within this of the line
    run_tau_ = p.fixed("physics.run.line_tau_s", 400);
    shift_fwd_max_ = p.fixed("physics.body.shift_fwd_max_mps", 3800);   // G5.95 (§8.196): our ball, forward, not a line run — the build-up jog (0 = shape_max)
    hold_walk_m_ = p.fixed("physics.body.hold_walk_m", 200000);   // G5.138 (§8.242): shipped as "walk anywhere past hold_walk_far_m" (200 m = the whole pitch)
    hold_walk_mps_ = p.fixed("physics.body.hold_walk_mps", 1500);
    hold_walk_far_m_ = p.fixed("physics.body.hold_walk_far_m", 15000);   // G5.138 (§8.242): only this far from the ball (0 = any distance)
    fwd_back_max_ = p.fixed("physics.body.fwd_back_max_mps", 3500);   // G5.96 (§8.197): forwards back toward our goal, holding, in danger too (0 = defend_max)
    carry_keep_ = p.fixed("physics.onball.carry_keep", 1000).raw > 0;   // G5.127 (§8.228): 0 = he walks at the man he'll pass to, as before
    fwd_back_roles_ = p.integer("physics.body.fwd_back_roles", 56);   // bit per Role CB FB DM AM WIDE ST; 56 = AM WIDE ST
    shape_danger_sprint_ = p.integer("physics.body.shape_danger_sprint", 0);
    lane_m_ = p.fixed("physics.block.lane_m", 0);              // G5.197 (§8.303), 0 = off
    lane_range_m_ = p.fixed("physics.block.lane_range_m", 30000);
    theirs_shift_y_ = p.fixed("physics.shape.theirs_shift_y", 0);
    theirs_cap_y_ = p.fixed("physics.shape.theirs_cap_y_m", 0);
    ours_shift_y_ = p.fixed("physics.shape.ours_shift_y", 0);
    ours_cap_y_ = p.fixed("physics.shape.ours_cap_y_m", 0);
    // Slice 3 (ai/Pieces.hpp): each man's book from the pieces he does not hold — game_team_missing_pieces (mig 5125:
    // game_player_pieces mastery 0, or a belief that neglects it) as pieces.t<team>.slot<k>.missing_<concept> rows. An engine
    // piece whose concept he lacks leaves his book (Marking 189, DoubleTeam 12; Press 190 = close-down, which the block
    // already honours by sending nobody). No rows = everyone on today's engine.
    FH_BEHAVIOUR(piece_book_from_rows);
    for (std::size_t s = 0; s < setup_.team_of_slot.size() && s < 32; ++s) {
        PieceBook b = PieceBook::engineDefault();
        const PieceBook all = b;
        const std::string pre = "pieces.t" + std::to_string(setup_.team_of_slot[s] & 1) + ".slot" + std::to_string(s < index_in_team_.size() ? index_in_team_[s] : 0) + ".missing_";
        for (int i = 0; i < all.size(); ++i) {
            const Piece* pc = all.at(i).piece;
            const int cid = tax::kBeh[static_cast<int>(pc->code())].concept_id;
            if (cid > 0 && p.fixed((pre + std::to_string(cid)).c_str(), 0).raw > 0) b.drop(pc);
        }
        books_[s] = b;
    }
}

void Brain::think(const World& world) const {
    const std::uint64_t now = world.tickCount();
    if (think_tick_ != ~0ull && now == think_tick_) return;
    if (think_tick_ == ~0ull || now < think_tick_) {
        for (std::uint8_t t = 0; t < 2; ++t) {
            teams_[t] = TeamAgent{};
            teams_[t].team = t;
            teams_[t].machine.init(teamStartState(), teamGlobalState(), now);
        }
        block_.reset();
        poss_.reset();
        for (std::uint8_t s = 0; s < 32; ++s) {
            players_[s] = PlayerAgent{};
            players_[s].slot = s;
            players_[s].machine.init(playerStartState(), playerGlobalState(), now);
            players_[s].read.team = s < setup_.team_of_slot.size() ? setup_.team_of_slot[s] : 0;
            players_[s].read.machine.init(teamStartState(), teamGlobalState(), now);
        }
    }
    think_tick_ = now;
    {   // Law 8.1 (mig 5381): the ends changed at half-time — each side's shape turns with its attack (base.y is world
        // y as the side attacks, mirrored for the side attacking -x), and every spell, mark and run is let go, as at the
        // start of the match. Ends kept (the harness): nothing changes.
        FH_BEHAVIOUR(shape_follows_the_ends);
        bool turned = false;
        for (std::uint8_t t = 0; t < 2; ++t) {
            const int a = world.attackSign(t);
            if (a == spec_attack_[t]) continue;
            for (auto& p : spec_[t].positions) p.base.y = -p.base.y;
            spec_attack_[t] = a;
            turned = true;
        }
        if (turned) { block_.reset(); poss_.reset(); }
    }
    for (auto& a : teams_) {
        const TeamCtx c{world, setup_.team_of_slot, phase_params_, now};
        a.machine.update(a, c);
    }
    const FlightRead& fr = reads_.flightRead(world);
    for (std::uint8_t t = 0; t < 2; ++t)
    {
        block_.assign(t, world, setup_.team_of_slot, role_of_slot_, fr, restartTaker(world, t));
        block_.doubleTeam().read(t, world, setup_.team_of_slot, block_.presser(t), match_seed_);   // the touchline trap (ai/concepts/DoubleTeam)
        {   // G5.72 (§8.173): marking, from each man's block spot
            std::vector<Vec2> spot_of(world.playerCount());
            std::vector<bool> marks(world.playerCount(), false);
            // Direct opponents (ai/concepts/DirectOpponent): the side without the ball pairs every
            // outfielder with one of theirs, from his place in the defensive shape. A recognition —
            // nobody's orders read it yet; it is what pressing distance and the rest will stand on.
            const auto& bo = world.ball().owner;
            const std::uint8_t has = bo ? setup_.team_of_slot[*bo] : (world.restartTeam() != 0xFF ? world.restartTeam() : world.lastTouchTeam());
            std::vector<Vec2> place(world.playerCount());
            Fixed64 sg_t = world.attackDir(t);
            for (std::uint8_t s = 0; s < world.playerCount() && s < 32; ++s) {
                if (world.sentOff(s)) continue;   // Law 12.4: he has left the field
                if (setup_.team_of_slot[s] != t || world.isKeeper(s)) continue;
                const PlayerView v = viewOf(s, world);
                sg_t = v.sg;
                marks[s] = v.role == Role::CB || v.role == Role::FB || v.role == Role::DM;
                if (marks[s]) spot_of[s] = block_.spot(v, world);
                if (has != t) place[s] = marks[s] ? spot_of[s] : block_.spot(v, world);
            }
            // And on the pairs, pressing distance (ai/concepts/PressingDistance): can each man reach
            // his while a pass to him travels? Read every tick; it moves a man only with the dial.
            if (has == t || has > 1) {
                block_.opponents().clear(t, setup_.team_of_slot);
                block_.pressDistance().clear(t, setup_.team_of_slot);
                block_.shadows().clear(t, setup_.team_of_slot);
            } else {
                block_.shadows().read(t, world, setup_.team_of_slot, sg_t);   // who each man hides from the ball (ai/concepts/CoverShadow)
                std::vector<std::int16_t> number(world.playerCount(), 0);
                std::vector<Fixed64> base_y(world.playerCount());
                for (std::uint8_t s = 0; s < world.playerCount() && s < setup_.team_of_slot.size(); ++s) {
                    if (world.sentOff(s)) continue;   // Law 12.4: he has left the field
                    const auto& pos = spec_[setup_.team_of_slot[s] & 1].positions[index_in_team_[s]];
                    number[s] = pos.number;
                    base_y[s] = pos.base.y;
                }
                block_.opponents().assign(t, world, setup_.team_of_slot, place, -sg_t * half_x_, number, base_y);
                block_.pressDistance().read(t, world, setup_.team_of_slot, block_.opponents(), place);
            }
            block_.assignMarks(t, world, setup_.team_of_slot, spot_of, marks);
        }
        poss_.assignRunners(t, world, setup_.team_of_slot, role_of_slot_, match_seed_);
        poss_.assignRuns(t, world, setup_.team_of_slot, role_of_slot_, match_seed_);
        poss_.assignFront(t, world, setup_.team_of_slot);
    }
    // Each man reads who has the ball himself: the team's reader, his own dwell (PlayerAgent::read).
    for (std::uint8_t s = 0; s < world.playerCount() && s < 32; ++s) {
        if (world.sentOff(s)) continue;   // Law 12.4: he has left the field
        FH_BEHAVIOUR(read_possession_own);
        PhaseParams pp = phase_params_;
        if (player_react_ticks_ || player_per_10m_ticks_) {
            const auto& bp = world.ball().pos;
            const auto& me = world.player(s).pos;
            const Fixed64 tens = math::length(Vec2{me.x - bp.x, me.y - bp.y}) * Fixed64::fromFraction(1, 10);
            pp.min_dwell_ticks += player_react_ticks_ + static_cast<std::uint32_t>(((tens * Fixed64::fromInt(static_cast<std::int32_t>(player_per_10m_ticks_))).raw) >> Fixed64::FRAC_BITS);
        }
        if (see_turn_) {
            FH_BEHAVIOUR(read_possession_see_turnover);
            const auto& rd = players_[s].read;
            if (rd.pending == 0xFF) noticed_at_[s] = 0;
            else if (!noticed_at_[s]) {
                const auto& bp = world.ball().pos;
                const auto& pl = world.player(s);
                const Vec2 to{bp.x - pl.pos.x, bp.y - pl.pos.y};
                const Fixed64 d = math::length(to);
                bool noticed = d <= feel_m_ || pl.face.x * to.x + pl.face.y * to.y >= fov_cos_ * d;   // near it, or it is in front of him
                // "Away!" / "Ours!": a mate within call_m who has read the new side call_delay already.
                for (std::uint8_t q = 0; !noticed && q < world.playerCount() && q < 32; ++q) {
                    FH_BEHAVIOUR(read_possession_hear_call);
                    if (q == s || setup_.team_of_slot[q] != setup_.team_of_slot[s]) continue;
                    const auto& rq = players_[q].read;
                    if (rq.pending != 0xFF || rq.side != rd.pending || now < read_since_[q] + call_delay_ticks_) continue;
                    const auto& qp = world.player(q).pos;
                    noticed = math::length(Vec2{qp.x - pl.pos.x, qp.y - pl.pos.y}) <= call_m_;
                }
                if (noticed || now >= rd.pending_since + unnoticed_max_ticks_) noticed_at_[s] = now;
            }
            // 12/04 the fast tail (benchmarks_tracking_turnreact_players.py: real men's within-1-s turns are mostly
            // the MOMENT, about a third the MAN): his reaction for this turn = see_react × (1 + spread·u + man·v),
            // u drawn per turn (the tick it turned), v once per man for the match; both 0 = the one reaction for all.
            std::uint32_t react = see_react_ticks_;
            if (rd.pending != 0xFF && (see_react_spread_.raw || see_react_man_.raw)) {
                FH_BEHAVIOUR(read_possession_reaction_spread);
                const Fixed64 u = core::detNoise(match_seed_, rd.pending_since, s, 140);
                const Fixed64 v = core::detNoise(match_seed_, 0, s, 141);
                Fixed64 k = Fixed64::one() + see_react_spread_ * u + see_react_man_ * v;
                if (k.raw < 0) k = Fixed64::zero();
                react = static_cast<std::uint32_t>(((k * Fixed64::fromInt(static_cast<std::int32_t>(see_react_ticks_))).raw) >> Fixed64::FRAC_BITS);
            }
            pp.min_dwell_ticks = noticed_at_[s]
                ? std::max<std::uint32_t>(phase_params_.min_dwell_ticks, static_cast<std::uint32_t>(noticed_at_[s] - rd.pending_since) + react)
                : 0x3FFFFFFFu;
        }
        const TeamCtx tc{world, setup_.team_of_slot, pp, now};
        players_[s].read.machine.update(players_[s].read, tc);
        if (players_[s].read.side != read_side_[s]) { read_side_[s] = players_[s].read.side; read_since_[s] = now; stayUpDecide(s, world, now); }
        else stayUpEnd(s, world);
    }
    for (std::uint8_t s = 0; s < world.playerCount() && s < 32; ++s) {
        if (world.sentOff(s)) continue;   // Law 12.4: he has left the field
        const PlayerCtx c{world, setup_.team_of_slot, block_, poss_, reads_, teams_[setup_.team_of_slot[s] & 1], now, &books_[s]};
        players_[s].machine.update(players_[s], c);
    }
    // The concept machines (ai/concepts/Machines), after the job states: each player's
    // marking-scheme, cover-shadow and pressing-distance machine reads the tick and moves.
    // The loose ball (in play, nobody on it): which side looks like getting it — each side's nearest
    // man, the other's nearest loose_margin_m further = that side's; inside the margin = 50/50.
    FH_BEHAVIOUR(machine_tick);
    FH_BEHAVIOUR(read_loose_ball_lean);
    std::int8_t loose[2] = {-2, -2};
    if (!world.ball().owner && world.restartTeam() == 0xFF && world.outStage() == 0) {
        Fixed64 near[2] = {Fixed64::fromInt(999), Fixed64::fromInt(999)};
        const auto& bp = world.ball().pos;
        for (std::uint8_t q = 0; q < world.playerCount() && q < 32; ++q) {
            if (world.sentOff(q)) continue;   // Law 12.4: he has left the field
            const auto& pq = world.player(q).pos;
            const Fixed64 d = math::length(Vec2{pq.x - bp.x, pq.y - bp.y});
            auto& n = near[setup_.team_of_slot[q] & 1];
            if (d < n) n = d;
        }
        const Fixed64 mg = block_.machines().params().loose_margin_m;
        for (int tm = 0; tm < 2; ++tm) {
            const Fixed64 mine = near[tm], theirs = near[1 - tm];
            loose[tm] = mine + mg < theirs ? 1 : theirs + mg < mine ? -1 : 0;
        }
    }
    // 11/28 Pass 1: each man's distance to the ball and his rank on his side (1 = nearest) — the
    // transition recognitions read them (labels only).
    FH_BEHAVIOUR(read_ball_rank);
    Fixed64 dball[32] = {};
    const auto& bpos = world.ball().pos;
    for (std::uint8_t q = 0; q < world.playerCount() && q < 32; ++q) {
        if (world.sentOff(q)) continue;   // Law 12.4: he has left the field
        const auto& pq = world.player(q).pos;
        dball[q] = math::length(Vec2{pq.x - bpos.x, pq.y - bpos.y});
    }
    for (std::uint8_t s = 0; s < world.playerCount() && s < 32; ++s) {
        if (world.sentOff(s)) continue;   // Law 12.4: he has left the field
        const std::uint8_t t = setup_.team_of_slot[s];
        const Phase ph = players_[s].read.phase();   // his own read
        const PlayerState* st = players_[s].machine.current();
        concepts::MachineSense ms;
        ms.job = world.isKeeper(s) ? concepts::Job::Keeper
               : st == DefendingBlock::holdBlockSpot() ? concepts::Job::Hold
               : st == DefendingBlock::pressBall() ? concepts::Job::Press
               : st == DefendingBlock::markMan() ? concepts::Job::Mark
               : st == DefendingBlock::chaseBall() ? concepts::Job::Chase
               : st == DefendingBlock::doubleTeamBall() ? concepts::Job::DoubleTeam : concepts::Job::Other;
        ms.their_ball = ph == Phase::DefendingBlock || ph == Phase::DefensiveTransition || ph == Phase::TheirSetPiece;
        ms.direct = block_.opponents().of(s);
        ms.mark = block_.markOf(t, s);
        ms.hidden = block_.shadows().hiddenBy(s);
        ms.screen = block_.shadows().screen(t);
        ms.step = block_.pressDistance().of(s).step;
        ms.shadow_press = block_.params().shadow_press;
        ms.press_hold = block_.params().press_hold;
        // Recover reads what the trainer's label always read: his place recover_m+ goal-side of him.
        if (ms.job == concepts::Job::Hold && ms.their_ball && trainer_recover_m_.raw > 0) {
            const PlayerView v = viewOf(s, world);
            const Vec2 spot = block_.spot(v, world);
            ms.behind = (world.player(s).pos.x - spot.x) * v.sg >= trainer_recover_m_;
        }
        ms.cover = block_.deepCb(t) == static_cast<int>(s);
        ms.sg = world.attackDir(t);
        ms.ball = Vec2{bpos.x, bpos.y};
        ms.d_ball = dball[s];
        ms.ball_rank = 1;
        for (std::uint8_t q = 0; q < world.playerCount() && q < 32; ++q)
            if (!world.sentOff(q) && q != s && setup_.team_of_slot[q] == t && !world.isKeeper(q) && (dball[q] < dball[s] || (dball[q] == dball[s] && q < s))) ++ms.ball_rank;
        if (ms.direct >= 0 && ms.direct < world.playerCount()) {
            const auto& dp = world.player(static_cast<SlotIndex>(ms.direct)).pos;
            ms.direct_pos = Vec2{dp.x, dp.y};
        }
        ms.carrier = world.ball().owner && setup_.team_of_slot[*world.ball().owner] != t ? static_cast<int>(*world.ball().owner) : -1;
        // 11/27: what the possession read, the press's approach / arrival and the duel read.
        ms.phase = static_cast<std::uint8_t>(ph);
        ms.loose = loose[t & 1];
        ms.me = Vec2{world.player(s).pos.x, world.player(s).pos.y};
        ms.my_vel = Vec2{world.player(s).vel.x, world.player(s).vel.y};
        ms.tackled = world.player(s).recovery_ticks > 0 && world.player(s).recovery_kind == 1;
        if (ms.carrier >= 0) {
            const auto& cp = world.player(static_cast<SlotIndex>(ms.carrier));
            ms.carrier_pos = Vec2{cp.pos.x, cp.pos.y};
            ms.carrier_face = cp.face;
            ms.carrier_vel = Vec2{cp.vel.x, cp.vel.y};
        }
        block_.machines().update(s, ms, now);
    }
}

Fixed64 Brain::slideY(const Vec2& base, Fixed64 ball_y, Fixed64 shift, Fixed64 cap) const {
    FH_BEHAVIOUR(block_slide_across);
    Fixed64 s = ball_y * shift;
    if (cap.raw > 0) {
        if (s > cap) s = cap;
        if (s < -cap) s = -cap;
    }
    Fixed64 v = base.y * half_y_ + s;
    const Fixed64 lim = half_y_ - Fixed64::fromInt(2);
    if (v > lim) v = lim;
    if (v < -lim) v = -lim;
    return v;
}

// G5.36 (§8.134): a wing-back — James: "the ball-side wing-back goes, the
// far-side one tucks in to make a back four". Without the ball the one on the
// ball's side (where it is going) stands at a wide man's depth; the other at a
// full-back's, tucked to a back four's full-back width (physics.shape.wb_tuck_y,
// the club 4-4-2's 15/85 = 0.7 of the half-width), sliding as the block does.
// With the ball both are the wide men.
// G5.38 (§8.138): his lateral spot without the ball — his formation width scaled
// to the real settled block's for his role and the ball's band (the block narrows
// toward its goal), then the slide toward the ball.
Fixed64 Brain::acrossDef(const Vec2& base, const PlayerView& v) const {
    FH_BEHAVIOUR(block_width_narrow);
    const Fixed64 off_line = half_x_ + v.ball_to.x * v.sg;
    const Fixed64 f = block_.widthFactor(v.role, off_line);
    return slideY(Vec2{base.x, base.y * f}, v.ball_to.y, theirs_shift_y_, theirs_cap_y_);
}

void Brain::wingBack(const FormationSpec::Pos& mine, PlayerView& v) const {
    FH_BEHAVIOUR(wingback_ball_side_goes_far_tucks);
    if (mine.role != "wing-back") return;
    v.role_ours = Role::Wide;
    if (v.ball_to.y * mine.base.y > Fixed64::zero()) { v.role = Role::Wide; return; }
    v.role = Role::FB;
    const Fixed64 side = mine.base.y.raw < 0 ? -Fixed64::one() : Fixed64::one();
    v.across_def = acrossDef(Vec2{mine.base.x, side * wb_tuck_y_}, v);
}

PlayerView Brain::viewOf(SlotIndex slot, const World& world) const {
    const std::uint8_t team = setup_.team_of_slot[slot];
    const FormationSpec::Pos& mine = spec_[team].positions[index_in_team_[slot]];
    PlayerView v;
    v.slot = slot;
    v.team = team;
    v.sg = world.attackDir(team);
    v.role = roleOfSlot(mine.role, mine.number);
    v.role_ours = v.role;
    v.keeper = world.isKeeper(slot);
    const FlightRead& fr = reads_.flightRead(world);
    // G5.30 (§8.128): where the ball is going — a free ball in play, the point
    // the race read's first man (either side) takes it; else where it is. The
    // block shifts while the ball travels, not after it lands.
    FH_BEHAVIOUR(block_shift_while_ball_travels);
    FH_BEHAVIOUR(read_ball_destination);
    v.ball_to = Vec2{world.ball().pos.x, world.ball().pos.y};
    if (fr.live) {
        int f = -1;
        for (int t = 0; t < 2; ++t) {
            const int j = fr.first[t];
            if (j >= 0 && j < static_cast<int>(fr.tick.size()) && fr.tick[j] >= 0 && (f < 0 || fr.tick[j] < fr.tick[f])) f = j;
        }
        if (f >= 0) v.ball_to = fr.at[f];
    }
    v.across_def = acrossDef(mine.base, v);
    wingBack(mine, v);
    FH_BEHAVIOUR(poss_width_by_ball);
    FH_BEHAVIOUR(poss_width_by_ball_band);   // the real widths table (Possession.cpp kRealWidthPm) this reads
    {   // G5.102 (§8.204): his formation width scaled to the real in-possession gap for his role and the ball's band
        const Fixed64 off_their = half_x_ - world.ball().pos.x * v.sg;
        const Fixed64 f = bandLookup(poss_.params().width[static_cast<int>(v.role_ours)], off_their);
        v.across_ours = slideY(Vec2{mine.base.x, mine.base.y * f}, world.ball().pos.y, ours_shift_y_, ours_cap_y_);
        if (poss_.params().slide_on) {   // G5.120 (§8.221): the slide by role and the ball's |y| (DFL ROLE WIDTH)
            Fixed64 y = mine.base.y * f * half_y_ + poss_.params().slideAt(static_cast<int>(v.role_ours), world.ball().pos.y);
            const Fixed64 lim = half_y_ - Fixed64::fromInt(2);
            if (y > lim) y = lim;
            if (y < -lim) y = -lim;
            v.across_ours = y;
        }
    }
    v.lone_ours = slot < lone_of_slot_.size() && lone_of_slot_[slot];
    v.chase_to = (fr.live && slot < fr.at.size() && fr.tick[slot] >= 0) ? fr.at[slot]
                                                                         : Vec2{world.ball().pos.x, world.ball().pos.y};
    if (block_.contester(team) == static_cast<int>(slot)) v.chase_to = block_.contestAt(team);   // G5.71: contest their high ball
    v.match_seed = match_seed_;
    return v;
}

bool Brain::actAs(const ActingState* st, SlotIndex slot, const World& world, Orders& o) const {
    const PlayerCtx c{world, setup_.team_of_slot, block_, poss_, reads_, teams_[setup_.team_of_slot[slot] & 1], world.tickCount()};
    return st->act(viewOf(slot, world), c, o);
}

// docs/tactics-trainer.md step 1: what this outfielder is doing out of possession
// (his side's phase a defending one),
// as the engine runs it — the presser (stand-off from DFL) and the loose ball's
// man by their states; in the block, the deeper CB of the pair (G5.41), a man
// whose spot is recover_m+ goal-side of him (closing it at the back pace,
// G5.32), else his block spot. Label only.
Act Brain::actOf(SlotIndex slot, const World& world, const Orders& o) const {
    if (slot >= world.playerCount() || world.isKeeper(slot)) return Act::None;
    const Phase ph = players_[slot & 31].read.phase();   // his own read; a loose ball in our own phase is not out of possession
    if (ph != Phase::DefendingBlock && ph != Phase::DefensiveTransition && ph != Phase::TheirSetPiece) return Act::None;
    const PlayerState* st = players_[slot & 31].machine.current();
    if (st == DefendingBlock::pressBall())   // on the lane to the receiver he hides, when his side presses on the cover shadow
        return block_.machines().of(slot, concepts::MachineId::CoverShadow).state == concepts::shadow::OnTheLane ? Act::PressShadow : Act::PressBall;
    if (st == DefendingBlock::chaseBall()) return Act::ChaseBall;
    if (st == DefendingBlock::doubleTeamBall()) return Act::DoubleTeam;
    if (st == DefendingBlock::markMan()) return Act::Mark;
    if (st != DefendingBlock::holdBlockSpot()) return Act::None;
    const std::uint8_t team = setup_.team_of_slot[slot];
    const Fixed64 sg = world.attackDir(team);
    if (trainer_recover_m_.raw > 0 && (world.player(slot).pos.x - o.target.x) * sg >= trainer_recover_m_) return Act::BlockRecover;
    if (block_.deepCb(team) == static_cast<int>(slot)) return Act::BlockCover;
    if (block_.machines().of(slot, concepts::MachineId::PressingDistance).state == concepts::pdist::Stepping)   // off his spot for his man
        return Act::PressDistance;
    return Act::BlockSpot;
}

Orders Brain::ordersFor(SlotIndex slot, const World& world) const {
    think(world);
    Orders o;
    if (!takeRestart(slot, world, o) && !playFreeKick(slot, world, o)) {
        bool held = false;
        // A restart shape is held until the dead ball is played (G4.58 / G5.2).
        if (hold_team_ != 0xFF && world.restartTeam() == hold_team_)
            for (const auto& [s, mark] : hold_) {
                FH_BEHAVIOUR(restart_shape_hold);
                if (s != slot) continue;
                const auto& b = world.ball().pos;
                if (distSq(Vec3{mark.x, mark.y, Fixed64::zero()}, b) < Fixed64::fromInt(4)) break;   // the taker
                o.move.move = seek(world.player(slot).pos, mark, Fixed64::fromFraction(1, 2));
                o.move.face = Vec2{b.x - world.player(slot).pos.x, b.y - world.player(slot).pos.y};
                o.why = Why::Hold;
                o.target = mark;
                held = true;
                break;
            }
        if (!held) {
            if (!setPieceShape(slot, world, o)) {
            const PlayerState* st = players_[slot & 31].machine.current();
            const auto* acting = dynamic_cast<const ActingState*>(st);
            if (!acting || !actAs(acting, slot, world, o)) actAs(DefendingBlock::holdBlockSpot(), slot, world, o);
            }
        }
    }
    intoTheLane(slot, world, o);
    keepLawDistance(slot, world, o);
    outOfTheirBox(slot, world, o);
    penaltyPlaces(slot, world, o);
    stayOnside(slot, world, o);
    if ((o.why == Why::InBehind || o.why == Why::IntoSpace) && o.other >= 0) poss_.noteLed(slot, static_cast<std::uint8_t>(o.other), o.target, world.tickCount());
    namePass(slot, world, o);
    brakeToArrive(slot, world, o, blockLead(slot, world, o));
    capAcross(slot, world, o);
    // Settled at his spot he faces the ball.
    if (o.move.face.x.raw == 0 && o.move.face.y.raw == 0 && (o.why == Why::Hold || o.why == Why::KeeperPosition)) {
        FH_BEHAVIOUR(hold_face_ball);
        const auto& me = world.player(slot);
        const auto& b = world.ball().pos;
        if (distSq(me.pos, Vec3{o.target.x, o.target.y, Fixed64::zero()}) <= Fixed64::fromInt(4))
            o.move.face = Vec2{b.x - me.pos.x, b.y - me.pos.y};
    }
    // G5.184 (§8.290): a free kick is struck from its spot — the taker stands over it to the release (it is live at his
    // first touch, so the on-ball choice carried it on: ours from 25-35 m out reached 0-25 m before the kick). Only
    // "nothing on" (Why::Dribble) still carries.
    if (restart_play_.fk_stand && world.freeKickSpell(slot) && o.why != Why::Dribble) {
        FH_BEHAVIOUR(fk_stand_over_ball);
        const auto& me = world.player(slot);
        o.move.move = Vec2{};
        o.move.face = Vec2{o.target.x - me.pos.x, o.target.y - me.pos.y};
    }
    dbg_anchor_[slot & 31] = o.target;
    return o;
}

// The taker of a held restart (G5.2): the keeper for his goal kick, the man a
// restart shape puts on the spot, else the nearest outfielder to the spot.
int Brain::restartTaker(const World& world, std::uint8_t team) const {
    FH_BEHAVIOUR(restart_taker);
    const Vec3& sp = world.restartSpot();
    if (world.restartKind() == core::MatchEventType::GoalKick) {
        for (SlotIndex i = 0; i < world.playerCount(); ++i)
            if (!world.sentOff(i) && setup_.team_of_slot[i] == team && world.isKeeper(i)) return i;
    }
    if (hold_team_ == team)
        for (const auto& [s, mark] : hold_)
            if (setup_.team_of_slot[s] == team && distSq(Vec3{mark.x, mark.y, Fixed64::zero()}, sp) < Fixed64::fromInt(9))
                return s;
    int best = -1;
    Fixed64 bd{};
    for (SlotIndex i = 0; i < world.playerCount(); ++i) {
        if (world.sentOff(i)) continue;   // Law 12.4: he has left the field
        if (setup_.team_of_slot[i] != team || world.isKeeper(i)) continue;
        const Fixed64 d = distSq(world.player(i).pos, sp);
        if (best < 0 || d < bd) { best = i; bd = d; }
    }
    return best;
}

bool Brain::takeRestart(SlotIndex slot, const World& world, Orders& out) const {
    if (!world.heldRestart() || world.restartTeam() != setup_.team_of_slot[slot]) return false;
    if (restartTaker(world, world.restartTeam()) != slot) return false;
    const auto& me = world.player(slot);
    const auto& ball = world.ball();
    if (ball.owner && *ball.owner == slot) {
        switch (world.restartKind()) {
            case core::MatchEventType::ThrowIn: return playThrow(slot, world, out);
            case core::MatchEventType::Corner:  return playCorner(slot, world, out);
            case core::MatchEventType::Penalty: return playPenalty(slot, world, out);
            default: break;
        }
        // Goal kick: the keeper's own ball — his on-ball state chooses it;
        // he doesn't stand on it for ever if it finds nothing.
        FH_BEHAVIOUR(keeper_goal_kick_long_fallback);
        actAs(Possession::onBall(), slot, world, out);
        const std::uint64_t waited = world.tickCount() - world.ownedAtTick();
        if (out.action == Action::None && waited >= static_cast<std::uint64_t>(restart_play_.keeper_wait_ticks)) {
            const Fixed64 sg = world.attackDir(setup_.team_of_slot[slot]);
            const Vec2 target{me.pos.x + sg * restart_play_.keeper_long_m, me.pos.y};
            out.move.move = seek(me.pos, target, Fixed64::fromFraction(1, 10));
            out.action = Action::LoftedKick;
            out.carry_m = aimedCarry(me.pos, target, rangeFor(world.skillOf(slot), restart_play_.keeper_long_m));
            out.why = Why::KeeperPunt;
            out.target = target;
        }
        return true;
    }
    // Walk to it: behind the line for a throw, behind the ball for a kick,
    // onto it once the referee has it ready.
    FH_BEHAVIOUR(restart_walk_to_spot);
    const Vec3& sp = world.restartSpot();
    Vec2 aim{Fixed64::zero(), Fixed64::zero()};
    if (world.restartKind() == core::MatchEventType::ThrowIn) aim = Vec2{sp.x, Fixed64::zero()};
    if (world.restartKind() == core::MatchEventType::Corner)
        aim = Vec2{sp.x, Fixed64::zero()};
    const Vec2 back = math::normalized(Vec2{sp.x - aim.x, sp.y - aim.y});
    const bool ready = world.outStage() == 0 && world.tickCount() >= world.restartReadyTick();
    const Fixed64 off = ready ? Fixed64::fromFraction(1, 4) : Fixed64::fromFraction(3, 4);
    const Vec2 stand{sp.x + back.x * off, sp.y + back.y * off};
    out.move.move = seek(me.pos, stand, Fixed64::fromInt(1), Fixed64::fromFraction(1, 20));
    out.move.face = Vec2{-back.x, -back.y};
    out.why = Why::TakeRestart;
    out.target = stand;
    return true;
}

bool Brain::playThrow(SlotIndex slot, const World& world, Orders& out) const {
    FH_BEHAVIOUR(throw_in_to_free_man);
    const std::uint8_t team = setup_.team_of_slot[slot];
    const Fixed64 sg = world.attackDir(team);
    const Vec2 from{world.restartSpot().x, world.restartSpot().y};
    const Vec2 infield{Fixed64::zero(), world.restartSpot().y.raw > 0 ? -Fixed64::one() : Fixed64::one()};
    out.move.face = infield;
    out.why = Why::ThrowIn;
    const std::uint64_t waited = world.tickCount() - world.ownedAtTick();
    if (waited < static_cast<std::uint64_t>(restart_play_.throw_look_ticks)) return true;
    const Fixed64 reach = world.officials().throwMaxM();
    int best = -1;
    Fixed64 bs{}, bfree{};
    Vec2 bat{};
    for (SlotIndex i = 0; i < world.playerCount(); ++i) {
        if (world.sentOff(i)) continue;   // Law 12.4: he has left the field
        if (i == slot || setup_.team_of_slot[i] != team || world.isKeeper(i)) continue;
        const auto& m = world.player(i);
        const Vec2 at{m.pos.x, m.pos.y};
        const Fixed64 d = math::length(Vec2{at.x - from.x, at.y - from.y});
        if (d < restart_play_.throw_min_m || d > reach) continue;
        Fixed64 free = restart_play_.throw_room_m;
        for (SlotIndex j = 0; j < world.playerCount(); ++j) {
            if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
            if (setup_.team_of_slot[j] == team) continue;
            const Fixed64 q = math::length(Vec2{world.player(j).pos.x - at.x, world.player(j).pos.y - at.y});
            if (q < free) free = q;
        }
        Fixed64 gained = (at.x - from.x) * sg;
        if (gained > restart_play_.throw_room_m) gained = restart_play_.throw_room_m;
        if (gained < -restart_play_.throw_room_m) gained = -restart_play_.throw_room_m;
        Fixed64 score = free + gained * restart_play_.throw_gain;
        const std::uint8_t carry = aimedCarry(Vec3{from.x, from.y, Fixed64::zero()}, at, reach);
        if (!reads_.loftSafe(world, slot, from, at, carry, Fixed64::fromFraction(1, 2))) score -= restart_play_.throw_room_m;
        if (best < 0 || score > bs) { best = i; bs = score; bfree = free; bat = at; }
    }
    const bool late = waited >= static_cast<std::uint64_t>(restart_play_.throw_wait_ticks);
    if (best < 0 || (bfree < restart_play_.throw_free_m && !late)) {
        if (!late) return true;
        // Nobody in range: down the line.
        bat = Vec2{from.x + sg * restart_play_.throw_room_m, from.y + infield.y * Fixed64::fromInt(3)};
    }
    out.move.move = math::normalized(Vec2{bat.x - from.x, bat.y - from.y});
    out.action = Action::LoftedKick;
    out.carry_m = aimedCarry(Vec3{from.x, from.y, Fixed64::zero()}, bat, reach);
    if (best >= 0) out.pass_to = static_cast<std::uint8_t>(best);
    out.other = static_cast<std::int16_t>(best);
    out.target = bat;
    return true;
}

// G5.40 (Law 14): the penalty. Where it goes is drawn from where real ones went
// (StatsBomb PL 2015/16, benchmarks_statsbomb_penalties.py): on target 93.4% (81.3%
// scored, 12.1% saved), off 6.6%; on target a median 2.38 m from the goal's centre
// (p25 1.83, p75 2.93), 0.64 m up (p25 0.18, p75 1.28) — the quartiles joined by
// straight lines, the ends to the post / the bar. The keeper still has to save it.
bool Brain::playPenalty(SlotIndex slot, const World& world, Orders& out) const {
    FH_BEHAVIOUR(penalty_kick);
    const auto& me = world.player(slot);
    const std::uint8_t team = setup_.team_of_slot[slot];
    const Fixed64 sg = world.attackDir(team);
    out.move.face = Vec2{sg, Fixed64::zero()};
    out.why = Why::Shoot;
    if (world.tickCount() - world.ownedAtTick() < static_cast<std::uint64_t>(restart_play_.corner_look_ticks))
        return true;
    auto roll = [&](int ch) {
        return (core::detNoise(match_seed_, world.ownedAtTick(), slot, ch) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    };
    // A piecewise-linear draw through 0 / p25 / median / p75 / top (cm).
    auto quart = [](Fixed64 u, const int (&q)[5]) {
        const Fixed64 k = u * Fixed64::fromInt(4);
        const int i = static_cast<int>(k.raw >> Fixed64::FRAC_BITS) > 3 ? 3 : static_cast<int>(k.raw >> Fixed64::FRAC_BITS);
        const Fixed64 f = k - Fixed64::fromInt(i);
        return Fixed64::fromFraction(q[i], 100) + Fixed64::fromFraction(q[i + 1] - q[i], 100) * f;
    };
    static const int kLat[5] = {0, 183, 238, 293, 350}, kHt[5] = {0, 18, 64, 128, 230};
    Fixed64 lat = quart(roll(51), kLat), ht = quart(roll(52), kHt);
    if (roll(53) < Fixed64::fromFraction(66, 1000)) {   // the miss: wide of the post or over
        if (roll(54) < Fixed64::fromFraction(1, 2)) lat = Fixed64::fromFraction(390, 100) + roll(55) * Fixed64::fromInt(2);
        else ht = Fixed64::fromFraction(260, 100) + roll(55);
    }
    const Fixed64 side = roll(56) < Fixed64::fromFraction(1, 2) ? -Fixed64::one() : Fixed64::one();
    out.target = Vec2{sg * half_x_, side * lat};
    out.aim_z = ht < Fixed64::fromFraction(15, 100) ? Fixed64::zero() : ht;
    out.move.move = math::normalized(Vec2{out.target.x - me.pos.x, out.target.y - me.pos.y});
    out.action = Action::Shot;
    return true;
}

// Law 14 (G5.40): until the penalty is kicked everyone but the taker and the
// defending keeper stands outside the penalty area and the arc (9.15 m from the
// mark), behind the ball — on a line 21 m out, across the area's width. The
// defending keeper stands on his line between the posts.
void Brain::penaltyPlaces(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(penalty_stay_out);
    if (!world.penaltySetup()) return;
    const Vec3& sp = world.restartSpot();
    const Fixed64 end = sp.x.raw > 0 ? Fixed64::one() : -Fixed64::one();   // the goal it is taken at
    const std::uint8_t team = setup_.team_of_slot[slot];
    if (world.isKeeper(slot)) {
        FH_BEHAVIOUR(keeper_penalty_on_line);
        if (team == world.restartTeam()) return;   // the taker's keeper: his own game
        const Vec2 t{end * half_x_ - end * Fixed64::fromFraction(1, 5), Fixed64::zero()};
        o.target = t;
        o.move.move = seek(world.player(slot).pos, t, Fixed64::fromFraction(1, 2));
        o.move.face = Vec2{-end, Fixed64::zero()};
        o.action = Action::None;
        o.why = Why::KeeperPosition;
        return;
    }
    if (team == world.restartTeam() && restartTaker(world, team) == slot) return;
    const auto& me = world.player(slot);
    // Outside the area and the arc (Law 14): the mark + the arc's radius (Law 1) + a stride.
    const Fixed64 line = half_x_ - (world.pitch().penaltyMarkDistance() + world.pitch().penaltyArcRadius() + Fixed64::fromFraction(17, 20));
    const bool aimed = o.target.x.raw != 0 || o.target.y.raw != 0;
    Vec2 t = aimed ? o.target : Vec2{me.pos.x, me.pos.y};
    if (t.x * end > line) t.x = line * end;
    o.target = t;
    o.move.move = seek(me.pos, t, Fixed64::fromFraction(1, 2));
    o.action = Action::None;
    o.why = Why::LawDistance;
}

bool Brain::playCorner(SlotIndex slot, const World& world, Orders& out) const {
    FH_BEHAVIOUR(corner_delivery);
    const Vec3& sp = world.restartSpot();
    const Fixed64 end = sp.x.raw > 0 ? Fixed64::one() : -Fixed64::one();
    out.move.face = Vec2{-end, sp.y.raw > 0 ? -Fixed64::one() : Fixed64::one()};
    out.why = Why::CornerKick;
    if (world.tickCount() - world.ownedAtTick() < static_cast<std::uint64_t>(restart_play_.corner_look_ticks))
        return true;
    return boxDelivery(slot, world, out, end, Vec2{sp.x, sp.y});
}

// G5.182 (§8.288): a free kick is live at the taker's first touch, so his on-ball state used to play it as open play — never
// into the box from 25-52 m (real 28-71%). At the real share by spot (one roll for his spell), he delivers it as a corner is.
bool Brain::playFreeKick(SlotIndex slot, const World& world, Orders& out) const {
    FH_BEHAVIOUR(fk_into_box);
    if (!world.freeKickSpell(slot)) return false;
    const auto& me = world.player(slot);
    const Fixed64 end = world.attackDir(setup_.team_of_slot[slot]);   // the end he attacks
    if (!fkIntoBox(world)) return false;
    out.why = Why::TakeRestart;
    return boxDelivery(slot, world, out, end, Vec2{me.pos.x, me.pos.y});
}

// G5.183: one roll a free kick, from its spot (it stays set after the ball is live), so the shape held before it and the
// taker's choice agree. Bands as fk_box: m off the line the awarded side attacks × inside / wide the box's width.
bool Brain::fkIntoBox(const World& world) const {
    const std::uint8_t team = world.restartTeam() != 0xFF ? world.restartTeam() : world.lastTouchTeam();
    if (team > 1) return false;
    const Vec3& sp = world.restartSpot();
    const Fixed64 end = world.attackDir(team);
    const Fixed64 d = half_x_ - sp.x * end;
    const int a = d < Fixed64::fromInt(25) ? 0 : d < Fixed64::fromInt(35) ? 1 : d < half_x_ ? 2 : 3;   // 35 m to halfway
    const int w = math::fx_abs(sp.y) >= world.pitch().penaltyAreaHalfWidth() ? 1 : 0;
    const std::uint64_t key = static_cast<std::uint64_t>(sp.x.raw) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(sp.y.raw);
    const Fixed64 u = (core::detNoise(match_seed_, key, team, 41) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    return u < restart_play_.fk_box[a][w];
}

// G5.183 (§8.289): while a corner or a free kick bound for the box waits, both sides take the set-piece shape (StatsBomb 360 at
// the kick, benchmarks_statsbomb360_setpiece.py: corners 5.4 attackers / 8.9 defenders in the box, 3.5 defenders in the six-yard
// box; free kicks 18-35 m 3.9 / 5.8, 35-52 m 1.4 / 2.3, ~6 / ~9 within 25 m). Ours stood in open-play shape (corners 2.3 / 3.7,
// free kicks ~0.5 / ~1). Each spot takes the nearest free outfielder of its side, once a restart; the rest play on as before.
bool Brain::setPieceShape(SlotIndex slot, const World& world, Orders& out) const {
    if (!restart_play_.set_shape || world.isKeeper(slot)) return false;
    std::uint8_t rt = world.restartTeam();
    int taker = -1;
    if (rt > 1) {   // G5.184: a free kick is live at the taker's first touch; the shape holds until he plays it
        const auto& ow = world.ball().owner;
        if (!ow || !world.freeKickSpell(*ow)) return false;
        rt = setup_.team_of_slot[*ow];
        taker = static_cast<int>(*ow);
    }
    const core::MatchEventType k = world.restartKind();
    const bool corner = k == core::MatchEventType::Corner;
    const Vec3& sp = world.restartSpot();
    const Fixed64 end = world.attackDir(rt);
    const Fixed64 d = half_x_ - sp.x * end;
    const bool fk = (k == core::MatchEventType::FreeKick || k == core::MatchEventType::Offside) && d >= Fixed64::fromInt(18) &&
                    d < half_x_ &&
                    (fkIntoBox(world) || (d < Fixed64::fromInt(25) && math::fx_abs(sp.y) < world.pitch().penaltyAreaHalfWidth()));   // G5.184: central within 25 m, a shot or a ball in — the wall and the box line are set
    if (!corner && !fk) return false;
    if (taker < 0) taker = restartTaker(world, rt);
    if (static_cast<int>(slot) == taker) return false;
    const std::uint64_t key = (static_cast<std::uint64_t>(sp.x.raw) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(sp.y.raw)) + rt * 7 + static_cast<std::uint64_t>(k) * 131;
    if (sps_.key != key) { sps_.key = key; buildSetPieceShape(world, rt, taker, corner, d); }
    if (!sps_.has[slot & 31]) return false;
    const auto& me = world.player(slot);
    const Vec2 at = sps_.at[slot & 31];
    out.move.move = seek(me.pos, at, Fixed64::fromFraction(1, 2));
    out.move.face = Vec2{sp.x - me.pos.x, sp.y - me.pos.y};
    out.why = Why::Hold;
    out.target = at;
    return true;
}

void Brain::buildSetPieceShape(const World& world, std::uint8_t rt, int taker, bool corner, Fixed64 d) const {
    for (auto& h : sps_.has) h = 0;
    const Vec3& sp = world.restartSpot();
    const Fixed64 end = world.attackDir(rt);
    const Fixed64 ys = sp.y.raw >= 0 ? Fixed64::one() : -Fixed64::one();   // the ball's side
    auto pt = [&](int depth_dm, int y_dm) { return Vec2{end * (half_x_ - Fixed64::fromFraction(depth_dm, 10)), ys * Fixed64::fromFraction(y_dm, 10)}; };
    auto take = [&](Vec2 at, bool attackers) {   // the nearest free outfielder of that side
        int best = -1; Fixed64 bd{};
        for (SlotIndex i = 0; i < world.playerCount(); ++i) {
            if (world.sentOff(i)) continue;   // Law 12.4: he has left the field
            if (sps_.has[i & 31] || world.isKeeper(i) || static_cast<int>(i) == taker || (setup_.team_of_slot[i] == rt) != attackers) continue;
            const Fixed64 q = math::lengthSquared(Vec2{world.player(i).pos.x - at.x, world.player(i).pos.y - at.y});
            if (best < 0 || q < bd) { best = static_cast<int>(i); bd = q; }
        }
        if (best >= 0) { sps_.has[best & 31] = 1; sps_.at[best & 31] = at; }
    };
    // Spots in dm: (m off their line × 10, across × 10 toward the ball's side).
    if (corner) {
        FH_BEHAVIOUR(sp_corner_defend_shape);
        FH_BEHAVIOUR(sp_corner_attack_shape);
        static const int kA[6][2] = {{60, 20}, {80, -10}, {110, 40}, {100, -60}, {130, 0}, {200, 0}};
        static const int kZ[3][2] = {{25, 30}, {35, 0}, {35, -30}};
        for (const auto& z : kZ) take(pt(z[0], z[1]), false);
        for (const auto& a : kA) take(pt(a[0], a[1]), true);
        for (int i = 0; i < 5; ++i) take(pt(kA[i][0] - 10, kA[i][1]), false);   // goal-side of each man in the box
        take(pt(90, 70), false);
        return;
    }
    const bool near = d < Fixed64::fromInt(35);
    // The wall: on the ball's line to the goal's middle, 9.15 m off the ball.
    FH_BEHAVIOUR(sp_fk_wall);
    const Vec2 goal{end * half_x_, Fixed64::zero()};
    const Vec2 dir = math::normalized(Vec2{goal.x - sp.x, goal.y - sp.y});
    const Vec2 side{-dir.y, dir.x};
    const Fixed64 w915 = Fixed64::fromFraction(915, 100);
    const int walls = near ? 3 : 1;
    for (int i = 0; i < walls; ++i) {
        const Fixed64 off = Fixed64::fromFraction(6 * (2 * i - (walls - 1)), 10);
        take(Vec2{sp.x + dir.x * w915 + side.x * off, sp.y + dir.y * w915 + side.y * off}, false);
    }
    if (near) {
        FH_BEHAVIOUR(sp_fk_box_lines);
        static const int kA[6][2] = {{125, -90}, {125, -30}, {125, 30}, {125, 90}, {190, 60}, {190, -60}};
        static const int kD[5][2] = {{120, -90}, {120, -30}, {120, 30}, {120, 90}, {80, 0}};
        for (const auto& a : kA) take(pt(a[0], a[1]), true);
        for (const auto& z : kD) take(pt(z[0], z[1]), false);
    } else {
        static const int kA[6][2] = {{175, -90}, {175, -30}, {175, 30}, {175, 90}, {125, 50}, {125, -50}};
        static const int kD[7][2] = {{170, -120}, {170, -60}, {170, 0}, {170, 60}, {170, 120}, {120, 40}, {120, -40}};
        for (const auto& a : kA) take(pt(a[0], a[1]), true);
        for (const auto& z : kD) take(pt(z[0], z[1]), false);
    }
}

// A lofted ball to the freest mate 3-14 m off their line within 12 m of the middle (else 11 m out, central) — the corner's.
bool Brain::boxDelivery(SlotIndex slot, const World& world, Orders& out, Fixed64 end, Vec2 sp) const {
    const auto& me = world.player(slot);
    const std::uint8_t team = setup_.team_of_slot[slot];
    Vec2 at{end * (half_x_ - world.pitch().penaltyMarkDistance()), Fixed64::zero()};
    int best = -1;
    Fixed64 bf{};
    for (SlotIndex i = 0; i < world.playerCount(); ++i) {
        if (world.sentOff(i)) continue;   // Law 12.4: he has left the field
        if (i == slot || setup_.team_of_slot[i] != team || world.isKeeper(i)) continue;
        const auto& m = world.player(i);
        const Fixed64 depth = half_x_ - m.pos.x * end;
        if (depth < Fixed64::fromInt(3) || depth > Fixed64::fromInt(14) ||
            math::fx_abs(m.pos.y) > Fixed64::fromInt(12))
            continue;
        Fixed64 free = Fixed64::fromInt(100);
        for (SlotIndex j = 0; j < world.playerCount(); ++j) {
            if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
            if (setup_.team_of_slot[j] == team) continue;
            const Fixed64 q = math::length(Vec2{world.player(j).pos.x - m.pos.x, world.player(j).pos.y - m.pos.y});
            if (q < free) free = q;
        }
        if (best < 0 || free > bf) { best = i; bf = free; at = Vec2{m.pos.x, m.pos.y}; }
    }
    out.move.move = math::normalized(Vec2{at.x - sp.x, at.y - sp.y});
    out.action = Action::LoftedKick;
    out.carry_m = aimedCarry(me.pos, at, rangeFor(world.skillOf(slot), Fixed64::fromInt(60)));
    if (best >= 0) out.pass_to = static_cast<std::uint8_t>(best);
    out.other = static_cast<std::int16_t>(best);
    out.target = at;
    return true;
}

// Their dead ball (G5.2): Law 15 two metres from the throw, Law 17 / Law 13
// the 9.15 m of a corner or free kick. His walk stops at the distance; if
// he's inside it, he backs off. Law 8 (mig 5380): a dropped ball is walked to by
// the one it is dropped for, everyone else (both sides) 4 m off; at a kick-off
// every man goes back into his own half and the side not kicking off outside 9.15 m.
void Brain::keepLawDistance(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(law_distance_at_restart);
    const std::uint8_t rt = world.restartTeam();
    if (rt == 0xFF) return;
    const core::MatchEventType k = world.restartKind();
    const std::uint8_t team = setup_.team_of_slot[slot];
    const auto& me = world.player(slot);
    const Vec3& sp = world.restartSpot();
    const bool aimed = o.target.x.raw != 0 || o.target.y.raw != 0;
    const Fixed64 stride = Fixed64::fromFraction(17, 20);   // he stands a stride clear, as at a penalty
    if (k == core::MatchEventType::DropBall && world.dropFor() == slot) {
        FH_BEHAVIOUR(law_dropped_ball_receiver);   // Law 8.2: the referee drops it for him
        const Vec2 t{sp.x, sp.y};
        o.move.move = seek(me.pos, t, Fixed64::zero());
        o.action = Action::None;
        o.target = t;
        o.why = Why::TakeRestart;
        return;
    }
    if (k == core::MatchEventType::Kickoff) {
        FH_BEHAVIOUR(law_kickoff_own_half);
        // Law 8.1: in his own half (team 0 defends -x); the side not kicking off also outside the circle's 9.15 m.
        // The man who takes it (restartTaker, as at every restart) walks onto the ball; the rest stand a stride clear.
        const Fixed64 own = -world.attackDir(team);
        if (team == rt && restartTaker(world, rt) == slot) {   // the taker walks onto the ball on the centre mark
            const Vec2 c{sp.x, sp.y};
            o.move.move = seek(me.pos, c, Fixed64::zero());
            o.action = Action::None;
            o.target = c;
            o.why = Why::TakeRestart;
            return;
        }
        Vec2 t = aimed ? o.target : Vec2{me.pos.x, me.pos.y};
        bool moved = false;
        if (t.x * own < stride) { t.x = own * stride; moved = true; }
        if (team != rt) {
            const Fixed64 r = restart_play_.kickoff_law_m + stride;
            Vec2 u{t.x - sp.x, t.y - sp.y};
            if (math::lengthSquared(u) < r * r) {
                if (u.x.raw == 0 && u.y.raw == 0) u = Vec2{own, Fixed64::zero()};
                u = math::normalized(u);
                t = Vec2{sp.x + u.x * r, sp.y + u.y * r};
                moved = true;
            }
        }
        const bool me_out = (me.pos.x * own).raw < 0 ||
                            (team != rt && math::lengthSquared(Vec2{me.pos.x - sp.x, me.pos.y - sp.y}) <
                                               restart_play_.kickoff_law_m * restart_play_.kickoff_law_m);
        if (!moved && !me_out) return;
        o.move.move = seek(me.pos, t, Fixed64::fromFraction(1, 2));
        o.action = Action::None;
        o.target = t;
        o.why = Why::LawDistance;
        return;
    }
    Fixed64 r{};
    if (k == core::MatchEventType::DropBall && world.dropFor() != 0xFF) r = restart_play_.drop_law_m;   // Law 8.2: both sides
    else if (rt == team) return;
    else if (k == core::MatchEventType::ThrowIn) r = restart_play_.throw_law_m;
    else if (k == core::MatchEventType::DropBall) r = restart_play_.drop_law_m;
    else if (k == core::MatchEventType::Corner || k == core::MatchEventType::Offside ||
             k == core::MatchEventType::FreeKick) r = restart_play_.kick_law_m;
    else return;
    Vec2 t = aimed ? o.target : Vec2{me.pos.x, me.pos.y};
    const Vec2 ds{t.x - sp.x, t.y - sp.y};
    const Vec2 dm{me.pos.x - sp.x, me.pos.y - sp.y};
    const Fixed64 rr = r * r;
    if (math::lengthSquared(ds) >= rr && math::lengthSquared(dm) >= rr) return;
    Vec2 u = math::lengthSquared(ds) >= rr ? ds : dm;
    if (u.x.raw == 0 && u.y.raw == 0) u = Vec2{-sp.x, -sp.y};
    u = math::normalized(u);
    t = Vec2{sp.x + u.x * r, sp.y + u.y * r};
    o.move.move = seek(me.pos, t, Fixed64::fromFraction(1, 2));
    o.action = Action::None;
    o.target = t;
    o.why = Why::LawDistance;
}

void Brain::outOfTheirBox(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(law_out_of_their_box_goal_kick);
    // Their goal kick (Law 16): every one of us stays outside their penalty
    // area until the ball is kicked — the man-marker picks his CB up on the
    // 18, not goal-side of him in the box. Whoever's in it walks out.
    if (world.boxClearTeam() != setup_.team_of_slot[slot] || world.isKeeper(slot)) return;
    const auto& ball = world.ball();
    const auto& me = world.player(slot);
    const Fixed64 end = ball.pos.x.raw < 0 ? -Fixed64::one() : Fixed64::one();   // the kicker's goal
    const Fixed64 line = half_x_ - (world.pitch().penaltyAreaDepth() + Fixed64::one());   // the penalty area (Law 1) + a metre
    const Fixed64 box_y = world.pitch().penaltyAreaHalfWidth() + Fixed64::one();
    auto inside = [&](const Vec2& p) { return p.x * end > line && math::fx_abs(p.y) < box_y; };
    const bool aimed = o.target.x.raw != 0 || o.target.y.raw != 0;
    Vec2 t = aimed ? o.target : Vec2{me.pos.x, me.pos.y};
    if (!inside(t) && !inside(Vec2{me.pos.x, me.pos.y})) return;
    if (inside(t)) t.x = line * end;
    o.move.move = seek(me.pos, t, Fixed64::fromFraction(1, 2));
    o.target = t;
}

// A kick to a mate (G4.81): name him, weight a ground pass to where it's aimed
// and lead it into a moving man's path; pressed in his control touch, a ground
// pass goes first time (G4.95b).
void Brain::namePass(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(pass_first_time_when_pressed);
    // One touch when pressed (G4.95b; pass-one-touch, recv-first-time):
    // still in his control touch (G4.92) with a man on him, a ground pass
    // to a mate goes first time — the lay-off, the wall pass back.
    // Without it a pressed receiver could only wait out his touch: 75% of
    // own-third dispossessions came inside it.
    if ((o.action == core::Action::ShortPass || o.action == core::Action::GroundKick) &&
        o.other >= 0 && world.ball().owner && *world.ball().owner == slot &&
        world.tickCount() < world.controlUntilTick()) {
        for (SlotIndex j = 0; j < world.playerCount(); ++j) {
            if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
            if (setup_.team_of_slot[j] == setup_.team_of_slot[slot]) continue;
            if (distSq(world.player(j).pos, world.player(slot).pos) < kPressureRadius * kPressureRadius) {
                o.first_time = true;
                break;
            }
        }
    }
    // A kick to a mate (G4.81): name him on the ball, and weight a
    // ground pass to the spot it's aimed at.
    if (o.action == core::Action::ShortPass || o.action == core::Action::GroundKick ||
        o.action == core::Action::LoftedKick) {
        FH_BEHAVIOUR(pass_lead_into_path);
        if (o.other >= 0 && o.other < static_cast<int>(world.playerCount()) && o.other != static_cast<int>(slot) &&
            setup_.team_of_slot[o.other] == setup_.team_of_slot[slot])
            o.pass_to = static_cast<std::uint8_t>(o.other);
        if (o.pass_to != 0xFF && o.carry_m == 0 && o.action != core::Action::LoftedKick) {
            const auto& p = world.player(slot).pos;
            // Into his path: a ball at his feet goes to where he'll be
            // when it gets there (flight time of the weighted pass,
            // Simpson on 1/v — speed falls linearly with distance), at
            // most lead_max 10 m on. A moving man was passed where he
            // stood: 4-8 m/s off, 2.5 s later he was 10-15 m away.
            const auto& mate = world.player(o.pass_to);
            if (distSq(mate.pos, Vec3{o.target.x, o.target.y, Fixed64::zero()}) < Fixed64::one()) {
                Vec2 at{mate.pos.x, mate.pos.y};
                for (int k = 0; k < 2; ++k) {
                    const Fixed64 d = math::length(Vec2{at.x - p.x, at.y - p.y});
                    const Fixed64 v0 = world.passSpeed(d), va = world.passArrive(d);
                    const Fixed64 vm = (v0 + va) / 2;
                    const Fixed64 t = d / 6 * (Fixed64::one() / v0 + Fixed64::fromInt(4) / vm + Fixed64::one() / va);
                    Vec2 lead{mate.vel.x * t, mate.vel.y * t};
                    const Fixed64 ll = math::length(lead), cap = Fixed64::fromInt(10);
                    if (ll > cap) lead = Vec2{lead.x * cap / ll, lead.y * cap / ll};
                    at = Vec2{mate.pos.x + lead.x, mate.pos.y + lead.y};
                    if (at.x > half_x_) at.x = half_x_;
                    if (at.x < -half_x_) at.x = -half_x_;
                    if (at.y > half_y_) at.y = half_y_;
                    if (at.y < -half_y_) at.y = -half_y_;
                }
                // The led ball is the one he strikes, so it's the one he
                // reads (G4.82): unsafe led, he plays the ball he checked.
                const Vec2 from{p.x, p.y};
                if (reads_.passSafe(world, slot, from, at,
                             world.passSpeed(math::length(Vec2{at.x - p.x, at.y - p.y})), Fixed64::one())) {
                    o.target = at;
                    // G5.127 (§8.228): on the ball, his feet stay on OnBall's carry until the release —
                    // walking at the man he'll pass to took 39% of a free middle-third carrier's ticks
                    // backward (carries there +0.1 m forward v StatsBomb +2.4). The kick reads target.
                    if (!(carry_keep_ && world.ball().owner && *world.ball().owner == slot))
                        o.move.move = seek(p, at, Fixed64::fromFraction(1, 10));
                    else
                        FH_BEHAVIOUR(pass_keep_carry_feet);
                }
            }
            const Fixed64 d = math::length(Vec2{o.target.x - p.x, o.target.y - p.y});
            const std::int64_t m = (d + Fixed64::fromFraction(1, 2)).raw >> Fixed64::FRAC_BITS;
            o.carry_m = static_cast<std::uint8_t>(m < 1 ? 1 : (m > 255 ? 255 : m));
        }
    }
}

// Brake to arrive (G4.80) [Reynolds 1999 "arrive"; Harper, Carling & Kiely
// 2019 on decelerations]: he runs no faster than he can still stop from,
// v ≤ √(v_end² + 2·b·d); the shape caps (G5.5 / G5.10 / G5.14, DFL-fitted).
// G5.30 (§8.128): how fast his block spot itself moves (m/s) — the spot for the
// ball a fifth of a second on along the carrier's run, less the spot now. Only
// holding the block with their man carrying it in play; a free ball's spot is
// where it will be taken, which stands still while it travels.
Vec2 Brain::blockLead(SlotIndex slot, const World& world, const Orders& o) const {
    // G5.58 (§8.159): meeting a rolling ball within track_m of it, he runs with
    // the ball's own velocity (less any part of it coming at him) and closes the
    // gap on top — tracking, as the block's G5.30. Braked to arrive at a meet
    // point that itself rolls on at 5 m/s, the receiver of a ball into space ran
    // beside it 0.6-0.9 m off for a second, slowing, outside the 0.5 m reach,
    // and it ran out (§8.158: 30% out, his closest 2.1 m).
    if (o.why == Why::MeetPass && track_ball_m_.raw > 0) {
        FH_BEHAVIOUR(recv_track_rolling_ball);
        const auto& b = world.ball();
        if (!b.owner && world.restartTeam() == 0xFF && world.outStage() == 0 && b.pos.z.raw == 0 && b.vel.z.raw == 0 &&
            (b.vel.x.raw != 0 || b.vel.y.raw != 0)) {
            const auto& me = world.player(slot);
            const Vec2 to_me{me.pos.x - b.pos.x, me.pos.y - b.pos.y};
            const Fixed64 d = math::length(to_me);
            if (d.raw > 0 && d <= track_ball_m_) {
                const Vec2 u{to_me.x / d, to_me.y / d};
                Vec2 lead{b.vel.x, b.vel.y};
                const Fixed64 at_me = math::dot(lead, u);
                if (at_me.raw > 0) lead = Vec2{lead.x - u.x * at_me, lead.y - u.y * at_me};
                return lead;
            }
        }
    }
    // G5.47 (§8.147): the front man's spot is their line less his gap — it moves
    // as the line does, so he runs with the line's own velocity (tracking).
    if (o.why == Why::Hold && poss_.onLine(setup_.team_of_slot[slot], slot) &&
        players_[slot & 31].machine.current() == Possession::support())
    {
        FH_BEHAVIOUR(front_man_rides_the_line);
        return Vec2{Possession::offsideLineVelX(setup_.team_of_slot[slot], world, setup_.team_of_slot), Fixed64::zero()};
    }
    // G5.72: marking, he runs with his man.
    if (o.why == Why::Mark && o.other >= 0 && o.other < world.playerCount()) {
        FH_BEHAVIOUR(mark_run_with_man);
        const auto& mv = world.player(static_cast<std::uint8_t>(o.other)).vel;
        return Vec2{mv.x, mv.y};
    }
    if (o.why != Why::Hold || players_[slot & 31].machine.current() != DefendingBlock::holdBlockSpot()) return Vec2{};
    FH_BEHAVIOUR(block_tracks_carrier);
    const auto& b = world.ball();
    if (!b.owner || world.restartTeam() != 0xFF || world.outStage() != 0) return Vec2{};
    if (setup_.team_of_slot[*b.owner] == setup_.team_of_slot[slot]) return Vec2{};
    const auto& cv = world.player(*b.owner).vel;
    if (cv.x.raw == 0 && cv.y.raw == 0) return Vec2{};
    const Fixed64 h = Fixed64::fromFraction(1, 5);
    PlayerView v = viewOf(slot, world);
    const Vec2 now = block_.spot(v, world);
    v.ball_to = Vec2{v.ball_to.x + cv.x * h, v.ball_to.y + cv.y * h};
    const FormationSpec::Pos& mine = spec_[v.team].positions[index_in_team_[slot]];
    v.across_def = acrossDef(mine.base, v);
    wingBack(mine, v);
    const Vec2 then = block_.spot(v, world);
    return Vec2{(then.x - now.x) / h, (then.y - now.y) / h};
}

// G5.31 (§8.129): holding shape, his pace by direction, not one cap — across
// and up the pitch at the shift's pace (shape_max), back toward our goal at
// the defending pace (defend_max; in danger, as §8.108 has it). The real side
// without the ball runs 5+ m/s across 2.0% of the time with their ball inside
// 40 m of its goal, 2.3% further out; back 9.2 / 2.8% (DFL,
// benchmarks_tracking_recover.py). One cap had ours across 17.1% in danger
// (uncapped) and back 0.6% outside it (the jog).
void Brain::capAcross(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(shape_pace_caps_by_direction);
    if (o.why != Why::Hold || shape_max_.raw <= 0) return;
    const Fixed64 top = world.player(slot).max_speed;
    if (top.raw <= 0) return;
    const Fixed64 lim = shape_max_ / top;
    if (o.move.move.y > lim) o.move.move.y = lim;
    else if (o.move.move.y < -lim) o.move.move.y = -lim;
    const Fixed64 sg = world.attackDir(setup_.team_of_slot[slot]);
    const Fixed64 fwd = o.move.move.x * sg;
    // G5.94 (§8.195): a run at their line goes at a run's pace; the shape's shift keeps shape_max.
    Fixed64 flim = lim;
    if (lineRun(slot, world, o)) flim = run_max_ / top;
    else if (shift_fwd_max_.raw > 0 && shift_fwd_max_ < shape_max_ && ourBall(slot, world)) flim = shift_fwd_max_ / top;   // G5.95 (§8.196): the build-up shift at a jog
    if (fwd > flim) o.move.move.x = flim * sg;
    // G5.96 (§8.197): a forward drops back at his own pace, in danger too — real ones stay up as the ball goes past.
    if (fwd_back_max_.raw > 0 && fwd_back_max_ < defend_max_ && ((fwd_back_roles_ >> static_cast<int>(role_of_slot_[slot])) & 1)) {
        FH_BEHAVIOUR(fwd_jog_back);
        if (-fwd > fwd_back_max_ / top) o.move.move.x = -(fwd_back_max_ / top) * sg;
    } else if (defend_max_.raw > 0 && !inDanger(slot, world) && -fwd > defend_max_ / top) o.move.move.x = -(defend_max_ / top) * sg;
}

// Mig 5113 (owner 11/28: "firmino looks unaware of offside line"; card #184 Stay onside): our ball, live — a man not on
// it, holding his shape or attacking the box (not running onto a pass), keeps his spot onside_m behind their offside
// line (their second-last man, halfway or the ball); past it, that spot is behind him, so he comes back toward our goal
// — the only way onside. Runs onto the line (RunLine / InBehind / IntoSpace) keep their own timing.
void Brain::stayOnside(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(stay_onside);
    if (onside_m_.raw <= 0 || (o.why != Why::Hold && o.why != Why::AttackBox) || world.isKeeper(slot)) return;
    if (!ourBall(slot, world) || (world.ball().owner && *world.ball().owner == slot)) return;
    const std::uint8_t team = setup_.team_of_slot[slot];
    const Fixed64 sg = world.attackDir(team);
    const Fixed64 lim = Possession::offsideLine(team, world, setup_.team_of_slot) - onside_m_;
    if (o.target.x * sg <= lim) return;
    o.target.x = lim * sg;
    o.move.move = seek(world.player(slot).pos, o.target, Fixed64::fromFraction(1, 10));
}

// G5.94 (§8.195): a holder with our ball making a RUN, not shifting with the shape — within
// run_zone of their offside line, his spot ahead of him and on the line or within run_tgap of it.
// Real players shift at a jog and run at the line at 5-6 m/s (DFL runs: speed over the run med
// 4.93, peak 5.45); ours did both at shape_max 4.5, so a run never arrived (§8.193-8.194).
// G5.95 (§8.196): our side has the ball, live (as lineRun reads it).
bool Brain::ourBall(SlotIndex slot, const World& world) const {
    FH_BEHAVIOUR(read_our_ball_live);
    const auto& b = world.ball();
    const std::uint8_t team = setup_.team_of_slot[slot];
    const bool ours = b.owner ? setup_.team_of_slot[*b.owner] == team : (world.restartTeam() == 0xFF && world.lastTouchTeam() == team);
    return ours && world.restartTeam() == 0xFF && world.outStage() == 0;
}

bool Brain::lineRun(SlotIndex slot, const World& world, const Orders& o) const {
    FH_BEHAVIOUR(line_run_pace);
    if (run_max_.raw <= 0 || o.why != Why::Hold) return false;
    const auto& b = world.ball();
    const std::uint8_t team = setup_.team_of_slot[slot];
    const bool ours = b.owner ? setup_.team_of_slot[*b.owner] == team : (world.restartTeam() == 0xFF && world.lastTouchTeam() == team);
    if (!ours || world.restartTeam() != 0xFF || world.outStage() != 0) return false;
    const Fixed64 sg = world.attackDir(team);
    const Fixed64 line = Possession::offsideLine(team, world, setup_.team_of_slot);
    const Fixed64 gap = line - world.player(slot).pos.x * sg, tgap = line - o.target.x * sg;
    return gap < run_zone_ && tgap < run_tgap_ && (o.target.x - world.player(slot).pos.x) * sg > Fixed64::one();
}

// Their ball inside shape_danger_m of our goal (G5.10, §8.108).
bool Brain::inDanger(SlotIndex slot, const World& world) const {
    FH_BEHAVIOUR(read_in_danger);
    if (shape_danger_.raw <= 0) return false;
    const auto& b = world.ball();
    const std::uint8_t team = setup_.team_of_slot[slot];
    const bool theirs = b.owner ? setup_.team_of_slot[*b.owner] != team : world.lastTouchTeam() != team;
    const Fixed64 sg = world.attackDir(team);
    return theirs && b.pos.x * sg + half_x_ < shape_danger_;
}

// G5.197 (§8.303): "get in line of the shot" [FH coaching]. Real shots have an outfielder a median 0.56 m off the ball-goal
// line (StatsBomb PL 15/16 freeze frames; 1+ within 1 m 71%); ours 3.4 m (27%) — the presser arrives beside the shooter and
// nobody else steps across. With their man on the ball within lane_range_m of our goal centre, a holder or marker of ours
// goal-side of him and within lane_m of that line moves his target onto it, keeping his distance along it.
void Brain::intoTheLane(SlotIndex slot, const World& world, Orders& o) const {
    FH_BEHAVIOUR(def_into_the_lane);
    if (lane_m_.raw <= 0 || (o.why != Why::Hold && o.why != Why::Mark)) return;
    const auto& b = world.ball();
    if (!b.owner || world.restartTeam() != 0xFF || world.outStage() != 0 || world.isKeeper(slot)) return;
    const std::uint8_t team = setup_.team_of_slot[slot];
    if (setup_.team_of_slot[*b.owner] == team) return;
    const Fixed64 sg = world.attackDir(team);
    const Vec2 g{-sg * half_x_, Fixed64::zero()};   // our goal centre
    const Vec2 bp{b.pos.x, b.pos.y};
    const Vec2 d{g.x - bp.x, g.y - bp.y};
    const Fixed64 L = math::length(d);
    if (L.raw <= 0 || L > lane_range_m_) return;
    const Vec2 u{d.x / L, d.y / L};
    const auto& me = world.player(slot);
    const Vec2 rp{me.pos.x - bp.x, me.pos.y - bp.y};
    const Fixed64 along = rp.x * u.x + rp.y * u.y;
    if (along < Fixed64::fromFraction(3, 2) || along > L - Fixed64::fromInt(2)) return;   // goal-side of the ball, in front of the goal
    const Fixed64 perp = math::fx_abs(rp.y * u.x - rp.x * u.y);
    if (perp > lane_m_) return;
    o.target = Vec2{bp.x + u.x * along, bp.y + u.y * along};
    o.move.move = seek(me.pos, o.target, Fixed64::fromFraction(1, 4));
}

// 12/04 brain slice 3, the first decision (DFL benchmarks_tracking_turnreact_roles.py: caught ahead of the ball after a loss,
// real strikers do not run home in 5 s 43 % of the time, attacking mids 32, wide men 20, CB / FB / DM 14-15; ours 1-9 %):
// the moment HIS read turns to theirs, a man ahead of the ball who is holding shape draws once whether he stays up as the
// outlet — physics.recover.stay_up_<role>. Staying, he holds the spot he stood on for stay_up_s, until his read turns back
// or the ball is level with him (then the block has him again).
void Brain::stayUpDecide(SlotIndex s, const World& world, std::uint64_t now) const {
    block_.clearStayUp(s);
    const std::uint8_t t = setup_.team_of_slot[s];
    if (players_[s].read.side == t || players_[s].read.side == 0xFF || world.isKeeper(s)) return;
    const Fixed64 share = block_.params().stay_up[static_cast<int>(roleOf(s))];
    if (share.raw <= 0) return;
    const auto& me = world.player(s).pos;
    const Fixed64 sg = world.attackDir(t);
    if ((me.x - world.ball().pos.x) * sg <= Fixed64::zero()) return;   // not ahead of the ball
    FH_BEHAVIOUR(recover_stay_up_decide);
    const Fixed64 u = (core::detNoise(match_seed_, now, s, 142) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    if (u < share) block_.setStayUp(s, Vec2{me.x, me.y}, now + block_.params().stay_up_ticks);
}

void Brain::stayUpEnd(SlotIndex s, const World& world) const {
    Vec2 spot{};
    if (!block_.stayingUp(s, 0, spot)) return;
    const Fixed64 sg = world.attackDir(setup_.team_of_slot[s]);
    if ((world.player(s).pos.x - world.ball().pos.x) * sg <= Fixed64::zero()) block_.clearStayUp(s);   // the ball is level with him
}

// Pass 2 (11/28): "is it our ball?" for his shape pace — the truth, or with physics.shape.by_read his own read
// (in possession, just won it, our set piece): the Shape machine's state driving him.
bool Brain::byRead(SlotIndex slot, bool truth) const {
    if (!shape_by_read_) return truth;
    const Phase ph = players_[slot & 31].read.phase();
    return ph == Phase::InPossession || ph == Phase::AttackingTransition || ph == Phase::OurSetPiece;
}

void Brain::brakeToArrive(SlotIndex slot, const World& world, Orders& o, Vec2 lead) const {
    switch (o.why) {
        case Why::Human: case Why::KeeperDive:
            return;
        default: break;
    }
    const auto& me = world.player(slot);
    if (world.ball().owner && *world.ball().owner == slot) return;
    if (o.target.x.raw == 0 && o.target.y.raw == 0) return;
    const bool leading = lead.x.raw != 0 || lead.y.raw != 0;
    // Settled on a moving spot he still moves with it.
    if (leading && math::lengthSquared(o.move.move).raw == 0) o.move.move = math::normalized(lead);
    const Fixed64 m2 = math::lengthSquared(o.move.move);
    if (m2.raw == 0 || me.max_speed.raw <= 0) return;
    const Vec2 d{o.target.x - me.pos.x, o.target.y - me.pos.y};
    const Fixed64 dist = math::length(d);
    if (dist.raw == 0 && !leading) return;
    const Fixed64 mlen = math::fx_sqrt(m2);
    // Only when he's actually running AT the target (a pass's target is the
    // receiver; a jockey's is the man).
    if (!leading && math::dot(o.move.move, d) < mlen * dist * Fixed64::fromFraction(9, 10)) return;
    Fixed64 v_end = Fixed64::zero();
    switch (o.why) {
        case Why::Chase: case Why::MeetPass:
            v_end = arrive_through_;
            break;
        case Why::Press: FH_BEHAVIOUR(press_arrive_with_carrier); {
            // G5.39 (§8.139): his spot moves with their carrier — he arrives at
            // it no slower than the carrier runs (tracking, not pursuit, as the
            // block's G5.30). Braked to arrive at 3 m/s on a spot running at goal
            // at 4-5, the presser trailed behind the carrier he was meant to be
            // goal-side of (the nearest man goal-side 32% with the ball 0-18 m
            // out; real 60%, DFL).
            v_end = arrive_through_;
            if (world.ball().owner) {
                const auto& cv = world.player(*world.ball().owner).vel;
                const Fixed64 cs = math::fx_sqrt(cv.x * cv.x + cv.y * cv.y);
                if (cs > v_end) v_end = cs;
            }
            break;
        }
        default: break;
    }
    Fixed64 v_ok = math::fx_sqrt(v_end * v_end + Fixed64::fromInt(2) * arrive_decel_ * dist);
    // G5.5 (§8.103): adjusting his shape he goes only as fast as the gap asks,
    // closing it in shape_tau_s. Off the ball real men spend 3.3% of the time
    // over 5 m/s (DFL tracking); ours 47.5%, 58% of that holding shape, and a
    // man running at the kick can't take the ball.
    // G5.10 (§8.108): not with their ball inside shape_danger_m of our goal —
    // there a man getting back into his shape goes at the defending pace
    // (the block that walked back was 9 m behind its spots with the ball wide
    // 18-30 m out, the offside line 4-5 m too high, the box empty).
    FH_BEHAVIOUR(shape_shift_at_a_jog);
    FH_BEHAVIOUR(def_danger_get_back);
    const bool danger = o.why == Why::Hold && inDanger(slot, world);
    if (o.why == Why::Hold && shape_tau_.raw > 0 && !danger) {
        // G5.14 (§8.111): with our ball the shape moves with it — he closes
        // the gap in shape_tau_ours_s. Eased over shape_tau_s (fitted to the
        // block without the ball, §8.103) every man trailed his spot by the
        // spot's own speed × tau, ~11 m: the side in possession stood 5-9 m
        // deeper than real at every ball band (DFL), front men and full-backs
        // 10 m, and ours_slope had been raised 0.45 → 0.9 to make up for it
        // (§8.102) — targets nobody reached. Real team centroids move in phase
        // with the ball [Frencken, Lemmink, Delleman & Visscher 2011].
        // Coaching: "move together with the ball" [FH].
        FH_BEHAVIOUR(shape_moves_with_our_ball);
        Fixed64 tau = shape_tau_;
        if (shape_tau_ours_.raw > 0) {
            const auto& b = world.ball();
            const std::uint8_t team = setup_.team_of_slot[slot];
            // 11/28 Pass 2 (Shape drives): with physics.shape.by_read on, "our ball" for his pace is HIS read (the
            // Shape machine's state), not the truth — a man who has not noticed the turnover keeps his old urgency.
            FH_BEHAVIOUR(shape_pace_by_read);
            const bool ours = byRead(slot, b.owner ? setup_.team_of_slot[*b.owner] == team
                                                  : (world.restartTeam() == 0xFF && world.lastTouchTeam() == team));
            if (ours) tau = shape_tau_ours_;
            // G5.32 (§8.130): without the ball, a spot goal-side of him (a metre+)
            // he closes in shape_tau_back_s — get goal-side first [FH coaching];
            // across and up he keeps the shift's patience. On one tau the block
            // reached the 40 m danger line behind its spots and sprinted from
            // there (back 5+ m/s 17.5% inside it, real 9.2; further out 1.1, real
            // 2.8 — DFL, benchmarks_tracking_recover.py). No row = off.
            FH_BEHAVIOUR(block_recover);
            const Fixed64 sgn = world.attackDir(setup_.team_of_slot[slot]);
            if (!ours && tau_back_.raw > 0 && d.x * sgn < -Fixed64::one()) tau = tau_back_;
            if (ours && lineRun(slot, world, o) && run_tau_.raw > 0) tau = run_tau_;   // G5.94: a run closes, it doesn't ease
        }
        const Fixed64 ease = dist / tau;
        if (ease < v_ok) v_ok = ease;
    }
    // 12/04 (brain slice 3): inside the danger zone he still closes the gap on a tau of its own — physics.body.shape_tau_danger_s.
    // Without it (0 = as before) every holder there ran at the defending pace however small his gap: 5+ m/s back inside 40 m
    // 4-6 s after the loss 27 % of steps v the real 12 % (DFL benchmarks_tracking_recover.py).
    if (danger && tau_danger_.raw > 0) {
        FH_BEHAVIOUR(def_danger_get_back_eased);
        const Fixed64 ease = dist / tau_danger_;
        if (ease < v_ok) v_ok = ease;
    }
    // G5.137 (§8.240): with our ball, not going forward, a man near his spot
    // walks — he doesn't run with every step it takes. Inside hold_walk_m his
    // pace is the walk; beyond it, walk + the excess gap / shape_tau_ours. Real
    // men off the ball walk (1-2 m/s) 35% of the time at every carrier pace,
    // ours 19% (DFL, §8.238): our spots move 4.8 m/s, mostly to and fro, and
    // every man tracked them. Run when the ball goes forward [FH coaching].
    FH_BEHAVIOUR(hold_walk_far_from_ball);
    Fixed64 walk_cap = Fixed64::zero();
    // G5.174 (§8.280): a FB on his touchline is pushing on, not easing into a spot — no walk cap (physics.touch.fb_walk 0)
    const bool touch_push = poss_.params().touch_fb_depth && poss_.params().touch_fb_run && poss_.spotBranch(slot) == 8 && roleOf(slot) == Role::FB;
    if (o.why == Why::Hold && !danger && hold_walk_m_.raw > 0 && !touch_push) {
        const auto& b = world.ball();
        const std::uint8_t team = setup_.team_of_slot[slot];
        const bool ours = byRead(slot, b.owner ? setup_.team_of_slot[*b.owner] == team
                                              : (world.restartTeam() == 0xFF && world.lastTouchTeam() == team));
        const Fixed64 sgw = world.attackDir(team);
        // G5.138 (§8.242): real men walk more the further they are from the ball (DFL: walking 26% of
        // frames within 10 m of the man on it, 42% beyond 30 m; 4+ m/s 22% → 8.5%). Walking everywhere,
        // our receivers took it under 2 m/s 71% of the time (real 45) and the side passed short and safe.
        const bool far = hold_walk_far_m_.raw == 0 ||
            math::lengthSquared(Vec2{b.pos.x - me.pos.x, b.pos.y - me.pos.y}) >= hold_walk_far_m_ * hold_walk_far_m_;
        if (far && ours && b.vel.x * sgw < poss_.params().run_ball_fwd && !lineRun(slot, world, o)) {
            walk_cap = hold_walk_mps_;
            if (dist > hold_walk_m_ && shape_tau_ours_.raw > 0) walk_cap = walk_cap + (dist - hold_walk_m_) / shape_tau_ours_;
            if (walk_cap < v_ok) v_ok = walk_cap;
        }
    }

    // A team shifts as a block at a jog and accepts the lag: most of what was
    // left over 5 m/s was a man 15 m+ off his target (§8.103).
    // G5.30 (§8.128): tracking, not pursuit — he runs with his spot's own
    // velocity and closes the gap on top of it. On gap/tau alone a man
    // trailed a moving spot by its speed × tau (/ the backpedal share facing
    // the ball): the block stood 1.5-3 m off its spots at every band, upfield
    // of them where the ball comes at us. Real team centroids move in phase
    // with the ball [Frencken, Lemmink, Delleman & Visscher 2011].
    // G5.50 (§8.150): a line job (front / second man) closes on his spot at most
    // front.close_mps on top of the line's own velocity — he walks or jogs into
    // a jumped spot; sprinting into it read as a run (ball-still runs 84.7 v 41.7).
    // With the ball going forward 2+ m/s the shape moves with it, and real men run
    // then (ours 167 v 167.4), so only with the ball not going forward.
    if (leading && o.why == Why::Hold && poss_.onLine(setup_.team_of_slot[slot], slot) &&
        poss_.params().front_close.raw > 0 && v_ok > poss_.params().front_close) {
        FH_BEHAVIOUR(poss_front_close_cap);
        const Fixed64 sgf = world.attackDir(setup_.team_of_slot[slot]);
        if (world.ball().vel.x * sgf < poss_.params().run_ball_fwd) v_ok = poss_.params().front_close;
    }
    if (leading && o.why == Why::MeetPass) {   // G5.58: with the ball, closing on top
        const Vec2 want = dist.raw > 0 ? Vec2{lead.x + d.x * v_ok / dist, lead.y + d.y * v_ok / dist} : lead;
        const Fixed64 sp = math::length(want);
        Vec2 w = want;
        if (sp > me.max_speed) w = Vec2{w.x * me.max_speed / sp, w.y * me.max_speed / sp};
        o.move.move = Vec2{w.x / me.max_speed, w.y / me.max_speed};
        return;
    }
    if (leading && o.why == Why::Hold) {
        const Vec2 want = dist.raw > 0 ? Vec2{lead.x + d.x * v_ok / dist, lead.y + d.y * v_ok / dist} : lead;
        Fixed64 cap = Fixed64::zero();
        if (!danger) cap = defend_max_;   // and by direction: capAcross
        else if (shape_danger_sprint_ == 0) cap = defend_max_;
        Fixed64 sp = math::length(want);
        Vec2 w = want;
        if (cap.raw > 0 && sp > cap) { w = Vec2{want.x * cap / sp, want.y * cap / sp}; sp = cap; }
        if (walk_cap.raw > 0 && sp > walk_cap) { w = Vec2{w.x * walk_cap / sp, w.y * walk_cap / sp}; sp = walk_cap; }
        if (sp > me.max_speed) w = Vec2{w.x * me.max_speed / sp, w.y * me.max_speed / sp};
        o.move.move = Vec2{w.x / me.max_speed, w.y / me.max_speed};
        return;
    }
    // Holding shape outside danger his pace is by direction (capAcross, G5.31).
    if (shape_max_.raw > 0 && o.why == Why::Hold && !danger && defend_max_ < v_ok) v_ok = defend_max_;
    if (danger && shape_danger_sprint_ == 0 && defend_max_.raw > 0 && defend_max_ < v_ok) v_ok = defend_max_;
    // A race to a MOVING ball (G4.84): arrive ON TIME, not just under
    // control. His target is where the flight read says he and the ball
    // meet, fr.tick ticks from now — so he runs at least dist / that time
    // (+10%). Braked on distance alone he was late, the next read picked a
    // nearer, later point, he braked again: receivers stood and waited (5.2
    // → 1.4 m/s traced) while the defender the read had beaten stepped in
    // front — 53% of the passes cut out were OURS by the read at the kick.
    // Not braking at all ran him past the spot before the ball came.
    switch (o.why) {
        FH_BEHAVIOUR(race_arrive_on_time);
        case Why::MeetPass: case Why::Chase: {
            if (world.ball().owner || world.restartTeam() != 0xFF) break;
            // G5.151 (§8.256): the man contesting their high ball attacks it — flat out, not on time. On time he met
            // their man there at best: the nearest of ours 2.5 m off a midfield drop (DFL 1.6), aerial duels 15 a
            // match (44.1). [FH coaching: attack the ball in the air]
            // G5.153 (§8.258): flat out, but braked to arrive on the spot. Unbraked, on their long ball into our third he got
            // there a second early at 7-8 m/s, ran on through it and pulled up 2-4 m past while the ball dropped behind him
            // (the contester not the nearest at the drop 16-18%; their nearest at a 70+ m drop 2.6 m, DFL 1.2).
            if (o.why == Why::Chase && contest_full_ && block_.contester(setup_.team_of_slot[slot]) == static_cast<int>(slot)) {
                if (!contest_brake_ || v_ok > me.max_speed) v_ok = me.max_speed;
                break;
            }
            const FlightRead& fr = reads_.flightRead(world);
            if (!fr.live || slot >= fr.tick.size() || fr.tick[slot] <= 0) break;
            const Fixed64 t = Fixed64::fromInt(fr.tick[slot]) * core::kTickDt;
            const Fixed64 need = dist / t * Fixed64::fromFraction(11, 10);
            if (need > v_ok) v_ok = need;
            break;
        }
        default: break;
    }
    const Fixed64 k = v_ok / me.max_speed;
    if (k >= mlen) return;
    o.move.move = Vec2{o.move.move.x * k / mlen, o.move.move.y * k / mlen};
}

}  // namespace fh::game::ai
