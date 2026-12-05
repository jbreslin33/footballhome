// game/src/ai/DefendingBlock.cpp — out of possession (G5.21, DESIGN §8.119).
#include "ai/DefendingBlock.hpp"

#include "ai/Possession.hpp"
#include "ai/Steering.hpp"
#include "core/Ball.hpp"
#include "core/PlayerSkill.hpp"
#include "math/FixedMath.hpp"

#include <algorithm>
#include <string>
#include "taxonomy/Behaviour.hpp"

namespace fh::game::ai {

using math::Fixed64;
using math::Vec2;
using math::Vec3;

namespace {

// Real (DFL, 7 matches, the side without the ball, in play, 5 Hz, SETTLED: 6 s+
// since it lost it, and the ball STILL: under 2 m/s toward or away from its line
// over the last second): mean metres off its own line by role, ball in bands
// 0-10 … 90-100 m off that line — benchmarks_tracking_lag.py (G5.42, §8.142).
// The spot is where he stands once he has caught up with the ball. Real men
// trail a moving ball as ours do (with it coming at them at 5+ m/s a real CB is
// 4-6 m higher than with it still; going away, 1.5-3.5 m deeper); G5.33's spots
// (§8.131) were the mean over every settled frame, that lag included, so ours
// caught up to a spot already ~1 s behind and then trailed it as well: 3.5-5 m
// high with the ball still at every band inside 50 m, the offside line 4 m high.
constexpr int kRealSpotDm[kRoleCount][kBandCount] = {   // decimetres
    { 77, 116, 170, 228, 275, 327, 368, 416, 449, 497},   // CB
    {104, 145, 189, 253, 290, 349, 391, 446, 475, 532},   // FB
    {138, 176, 230, 308, 358, 414, 461, 527, 565, 619},   // DM/CM
    {274, 285, 307, 391, 444, 510, 562, 627, 703, 772},   // AM
    {193, 238, 266, 352, 392, 456, 507, 574, 621, 713},   // WIDE
    {390, 374, 402, 471, 502, 566, 611, 676, 737, 829},   // ST
};
const char* const kRoleKey[kRoleCount] = {"cb", "fb", "dm", "am", "wide", "st"};

// G5.38 (§8.138): the settled block's width (DFL, 6 s+ since it lost it, by the
// ball's 10 m band off its line): the real gap between a role's pair — CB 9.5 →
// 12 m, FB 23.7 → 36, WIDE 24.5 → 32.7, DM/CM 9.6 → 12 — over the standard
// game's own settled gap with no factor (its men already stand ~20% inside their
// formation width: the slide and its caps), permille — real / game-before, fitted
// so the game's pairs measure the real gaps (benchmarks_tracking_possession.py and
// fh-game-match SETTLED WIDTH). AM and ST: no pair
// in the data, kept whole. A real block narrows toward its goal: its full-backs
// stand half their formation width apart with the ball 0-20 m out.
constexpr int kRealWidthPm[kRoleCount][kBandCount] = {
    {860, 900, 940, 820, 800, 800, 800, 850, 840, 830},   // CB
    {500, 510, 555, 600, 640, 700, 720, 745, 760, 740},   // FB
    {890, 770, 860, 860, 920, 950, 970, 920, 870, 730},   // DM/CM
    {1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000},   // AM
    {660, 660, 750, 840, 910, 970, 970, 940, 940, 860},   // WIDE
    {1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000},   // ST
};

bool inPlay(const core::World& w) { return w.restartTeam() == 0xFF && w.outStage() == 0; }

// Where a pro defender of his role stands for this ball.
class HoldBlockSpot final : public ActingState {
public:
    std::uint8_t id() const override { return 1; }
    const char* name() const override { return "hold the block spot"; }
    bool act(const PlayerView& v, const PlayerCtx& c, Orders& o) const override {
        const auto& me = c.world.player(v.slot);
        o.target = c.block.spot(v, c.world);
        Vec2 up{};
        if (c.block.stayingUp(v.slot, c.tick, up)) { FH_BEHAVIOUR(recover_stay_up_outlet); o.target = up; }   // 12/04: he stays up as the outlet
        // His pressing-distance machine's proposal (ai/concepts/Machines), when it is awake.
        c.block.machines().bendHold(v.slot, c.block.pressDistance().of(v.slot).step, c.block.params().press_hold, o.target);
        o.move.move = seek(me.pos, o.target, Fixed64::fromFraction(1, 2));
        o.why = Why::Hold;
        return true;
    }
};

// The one man who steps to their carrier: stand_off metres goal-side of him,
// on his line to our goal; in reach and goal-side he may dive in.
class PressBall final : public ActingState {
public:
    std::uint8_t id() const override { return 2; }
    const char* name() const override { return "press the ball"; }
    bool act(const PlayerView& v, const PlayerCtx& c, Orders& o) const override {
        FH_BEHAVIOUR(press_ball);
        const auto& ball = c.world.ball();
        const bool flight = !ball.owner && c.block.pressFlight(v.team);   // G5.82: their pass still travelling
        if (!ball.owner && !flight) return false;
        const auto& me = c.world.player(v.slot);
        const Vec2 crp = flight ? c.block.pressAt(v.team) : Vec2{c.world.player(*ball.owner).pos.x, c.world.player(*ball.owner).pos.y};
        const Vec2 own_goal{-v.sg * c.world.pitchHalfX(), Fixed64::zero()};
        const Vec2 to_goal{own_goal.x - crp.x, own_goal.y - crp.y};
        const Fixed64 len = math::length(to_goal);
        const Fixed64 off_line = c.world.pitchHalfX() + (flight ? crp.x : ball.pos.x) * v.sg;   // ball metres off our line
        const int band = off_line < Fixed64::fromInt(18) ? 0 : off_line < Fixed64::fromInt(35) ? 1
                       : off_line < Fixed64::fromInt(52) ? 2 : off_line < Fixed64::fromInt(70) ? 3 : 4;
        // G5.218 (§8.324): their ball 70 m+ off our line — a real side closes it by the touchline (nearest man p25 / med /
        // p75 2.9 / 5.3 / 8.8 m) and stands off it in the middle (4.9 / 8.9 / 13.5), DFL benchmarks_tracking_deepwide.py;
        // the one row for the band (3.7 / 8.0 / 13.3) was the two blended. Rows physics.press.stand_off_deep_{c,w}_*; none = the band's.
        FH_BEHAVIOUR(press_tight_wide_loose_central);
        const int dw = band == 4 ? (math::fx_abs(flight ? crp.y : ball.pos.y) >= c.world.pitch().penaltyAreaHalfWidth() ? 1 : 0) : -1;
        const auto& q = dw >= 0 && c.block.params().stand_off_deep[dw][1].raw > 0 ? c.block.params().stand_off_deep[dw] : c.block.params().stand_off[band];
        const Fixed64 u = (core::detNoise(v.match_seed, c.world.ownedAtTick(), v.slot, 30) + Fixed64::one()) *
                          Fixed64::fromFraction(1, 2);   // [0, 1): p25 … p75
        Fixed64 off = u < Fixed64::fromFraction(1, 2) ? q[0] + (q[1] - q[0]) * u * 2
                                                      : q[1] + (q[2] - q[1]) * (u * 2 - Fixed64::one());
        // 11/29: his plan's press intensity — closer (stand_off_x < 1) for a side that presses harder (Klopp)
        FH_BEHAVIOUR(press_plan_intensity);
        off = off * c.block.params().plan_stand_off_x[v.team & 1];
        // G5.242 (§8.348) engage-or-contain, "he is pinned on the touchline": within pinned_m of it a real man on the ball has
        // an opponent inside 1.5 m 15% of his time (11% in the middle; DFL, benchmarks_tracking_fbline.py THE ENGAGE CUE).
        FH_BEHAVIOUR(press_step_in_pinned_touchline);
        const auto& ep = c.block.params();
        if (!flight && ep.pinned_scale.raw > 0 && c.world.pitchHalfY() - math::fx_abs(ball.pos.y) < ep.pinned_m) off = off * ep.pinned_scale;
        o.target = len.raw > 0 ? Vec2{crp.x + to_goal.x * off / len, crp.y + to_goal.y * off / len}
                               : crp;
        // His cover-shadow machine's proposal (ai/concepts/Machines), when it is awake: onto the
        // lane to the receiver it is hiding (the one it woke for, kept while it is committed).
        if (!flight) {
            const auto& cs = c.block.machines().of(v.slot, concepts::MachineId::CoverShadow);
            if (cs.state == concepts::shadow::OnTheLane && cs.other >= 0 && cs.other < c.world.playerCount()) {
                const auto& rp = c.world.player(static_cast<core::SlotIndex>(cs.other)).pos;
                c.block.machines().bendPress(v.slot, crp, off, Vec2{rp.x, rp.y}, ep.shadow_press, o.target);
            }
            // Mig 5090: the plan's angle — his press arrives along the pass to THAT man (their number, the nearest of
            // them to the carrier): Klopp's winger curves in with their full-back in his shadow, his false 9 hides their 6.
            if (const std::uint16_t sh = c.block.planShadow(v.team, c.block.numberOf(v.slot))) {
                FH_BEHAVIOUR(press_plan_angle);
                int hid = -1; Fixed64 hd{};
                for (std::uint8_t t = 0; t < c.world.playerCount() && t < c.team_of_slot.size(); ++t) {
                    if (c.world.sentOff(t)) continue;   // Law 12.4: he has left the field
                    if (c.team_of_slot[t] == v.team || t == *ball.owner || c.world.isKeeper(t)) continue;
                    const int tn = c.block.numberOf(t);
                    if (tn < 1 || tn > 11 || !(sh & (1u << tn))) continue;
                    const Fixed64 d = distSq(c.world.player(t).pos, c.world.player(*ball.owner).pos);
                    if (hid < 0 || d < hd) { hid = t; hd = d; }
                }
                if (hid >= 0) {
                    const auto& rp = c.world.player(static_cast<core::SlotIndex>(hid)).pos;
                    const Vec2 to_r{rp.x - crp.x, rp.y - crp.y};
                    const Fixed64 lr = math::length(to_r);
                    if (lr > off) o.target = Vec2{crp.x + to_r.x * off / lr, crp.y + to_r.y * off / lr};
                }
            }
        }
        o.move.move = seek(me.pos, o.target, Fixed64::fromFraction(1, 10));
        o.move.face = flight ? Vec2{ball.pos.x - me.pos.x, ball.pos.y - me.pos.y} : Vec2{crp.x - me.pos.x, crp.y - me.pos.y};
        o.other = ball.owner ? static_cast<std::int16_t>(*ball.owner) : static_cast<std::int16_t>(-1);
        o.why = Why::Press;
        // mig 5095 / 5111: behind the plan's line of engagement he contains — closes him down and dives in only when it's
        // really on: his tackle rate × physics.plan.contain_tackle (0 = never; it cost the fouls real mid blocks give away).
        FH_BEHAVIOUR(press_plan_contain);
        const bool contain = c.block.pressContain(v.team);
        FH_BEHAVIOUR(press_tackle_flat_clock);
        const bool goal_side = (me.pos.x - crp.x) * v.sg < Fixed64::zero();
        if (!flight && goal_side && distSq(me.pos, ball.pos) < core::kTackleReach * core::kTackleReach) {
            Fixed64 per_tick = c.block.params().tackle_per_s * core::kTickDt;
            if (contain) per_tick = per_tick * c.block.params().plan_contain_tackle;
            // G5.242 (§8.348) engage-or-contain, "your cover has arrived": with a second defender within 5 m the ball is taken
            // off a man's feet 0.58-0.74 times a second v 0.44-0.53 alone (DFL) — ×1.38.
            if (ep.engage_cover.raw > 0) {
                FH_BEHAVIOUR(press_engage_cover_arrived);
                bool cover = false;
                for (std::uint8_t j = 0; j < c.world.playerCount() && !cover; ++j)
                    cover = !c.world.sentOff(j) && j != v.slot && c.world.player(j).team == me.team && !c.world.isKeeper(j) &&
                            distSq(c.world.player(j).pos, ball.pos) < ep.engage_cover_m * ep.engage_cover_m;
                if (cover) per_tick = per_tick * ep.engage_cover;
            }
            // Double-team (ai/concepts/DoubleTeam): the second man in reach too — the covered rate is shared, half each.
            if (const auto& dt = c.block.doubleTeam().of(v.team); c.block.doubleTeams(v.team, dt.second) &&
                distSq(c.world.player(static_cast<core::SlotIndex>(dt.second)).pos, ball.pos) < core::kTackleReach * core::kTackleReach)
                per_tick = per_tick * Fixed64::fromFraction(1, 2);
            const Fixed64 n = core::detNoise(v.match_seed, c.tick, v.slot, 29);   // [-1, 1)
            if ((n + Fixed64::one()) * Fixed64::fromFraction(1, 2) < per_tick) o.action = core::Action::Tackle;
        }
        return true;
    }
};

// Double-team (ai/concepts/DoubleTeam, game_concepts 12): the second man closes the carrier's inside —
// between him and the middle, level with him — so the touchline and the presser shut him in; in reach he has
// his own tackle clock, on the presser's rate (as engage-or-contain's "your cover has arrived").
class DoubleTeamBall final : public ActingState {
public:
    std::uint8_t id() const override { return 10; }
    const char* name() const override { return "double-team"; }
    bool act(const PlayerView& v, const PlayerCtx& c, Orders& o) const override {
        FH_BEHAVIOUR(dt_close_the_inside);
        const auto& ball = c.world.ball();
        const auto& r = c.block.doubleTeam().of(v.team);
        if (!ball.owner || r.carrier < 0 || static_cast<int>(*ball.owner) != r.carrier) return false;
        const auto& me = c.world.player(v.slot);
        o.target = r.spot;
        o.move.move = seek(me.pos, o.target, Fixed64::fromFraction(1, 10));
        o.move.face = Vec2{ball.pos.x - me.pos.x, ball.pos.y - me.pos.y};
        o.other = static_cast<std::int16_t>(r.carrier);
        o.why = Why::Press;
        // The real rate with a second man close (DFL, §8.348: ×engage_cover) is the ball taken by EITHER of them —
        // so with both in reach they share it, half each; alone in reach he has it all.
        if (distSq(me.pos, ball.pos) < core::kTackleReach * core::kTackleReach) {
            FH_BEHAVIOUR(dt_tackle_in_reach);
            Fixed64 per_tick = c.block.params().tackle_per_s * core::kTickDt;
            if (c.block.params().engage_cover.raw > 0) per_tick = per_tick * c.block.params().engage_cover;   // his cover is the presser
            const int pr = c.block.presser(v.team);
            if (pr >= 0 && distSq(c.world.player(static_cast<core::SlotIndex>(pr)).pos, ball.pos) < core::kTackleReach * core::kTackleReach)
                per_tick = per_tick * Fixed64::fromFraction(1, 2);
            const Fixed64 n = core::detNoise(v.match_seed, c.tick, v.slot, 126);   // [-1, 1)
            if ((n + Fixed64::one()) * Fixed64::fromFraction(1, 2) < per_tick) o.action = core::Action::Tackle;
        }
        return true;
    }
};

// His team's man for a loose ball goes to where he can take it.
class ChaseBall final : public ActingState {
public:
    std::uint8_t id() const override { return 3; }
    const char* name() const override { return "chase the ball"; }
    bool act(const PlayerView& v, const PlayerCtx& c, Orders& o) const override {
        FH_BEHAVIOUR(chase_ball);
        o.target = v.chase_to;
        Fixed64 arrive = Fixed64::fromFraction(1, 10);
        // 12/01 (physics.keeper.claim_set): a keeper going for a ball still in the air sets his feet under the read's point —
        // he eases off over his own stopping run (speed x brake tau) — not the run-through of a chase on the ground. Before,
        // he arrived at full pace, ran 1.5 m past the point, was under the ball while it was still 3.4 m up, and it dropped
        // in behind him (GAME_KEEPER_TRACE, sim v real 12/01).
        if (c.poss.params().keeper_claim_set && c.world.isKeeper(v.slot) && !c.world.ball().owner &&
            c.world.ball().pos.z > Fixed64::one()) {
            FH_BEHAVIOUR(keeper_sets_under_the_drop);
            const auto& me = c.world.player(v.slot);
            const Fixed64 sp = math::length(math::Vec2{me.vel.x, me.vel.y});
            const Fixed64 stop = sp * c.world.body(v.slot).brakeTau();
            if (stop > arrive) arrive = stop;
        }
        o.move.move = seek(c.world.player(v.slot).pos, o.target, arrive);
        o.why = Why::Chase;
        return true;
    }
};

// G5.72 (§8.173): goal-side of the man he marks, mark_d off him on the man's line to our goal's
// centre, running with him (Brain::blockLead) and facing the ball. Coaching: goal-side, see man
// and ball; tighter the nearer our goal [FH, fitted to DFL].
class MarkMan final : public ActingState {
public:
    std::uint8_t id() const override { return 4; }
    const char* name() const override { return "mark his man"; }
    bool act(const PlayerView& v, const PlayerCtx& c, Orders& o) const override {
        FH_BEHAVIOUR(block_mark);
        const int m = c.block.markOf(v.team, v.slot);
        if (m < 0) return false;
        const auto& me = c.world.player(v.slot);
        if (c.block.params().mark_mind) {   // the marking mind: his own eyes, memory and step (ai/concepts/Marking)
            const concepts::MarkView mv = c.block.markMind(v, m, c.world);
            o.target = mv.target;
            o.move.move = seek(me.pos, o.target, mv.full_pace ? Fixed64::fromFraction(1, 2) : Fixed64::fromFraction(1, 4));
            o.move.face = mv.face;
            o.other = static_cast<std::int16_t>(m);
            o.why = Why::Mark;
            return true;
        }
        o.target = c.block.markPoint(v.team, m, c.world);
        o.move.move = seek(me.pos, o.target, Fixed64::fromFraction(1, 4));
        FH_BEHAVIOUR(mark_see_man_and_ball);
        o.move.face = Vec2{c.world.ball().pos.x - me.pos.x, c.world.ball().pos.y - me.pos.y};
        o.other = static_cast<std::int16_t>(m);
        o.why = Why::Mark;
        return true;
    }
};

const MarkMan kMark;
const HoldBlockSpot kHold;
const PressBall kPress;
const ChaseBall kChase;
const DoubleTeamBall kDoubleTeam;

}  // namespace

// The man assignMarks gave him is his for as long as it says so (the zone, the handover are
// its): within that he marks him man-to-man — the mind's steps, on what he has SEEN of him.
concepts::MarkView DefendingBlock::markMind(const PlayerView& v, int man, const core::World& world) const {
    const std::uint8_t s = v.slot & 31;
    if (mind_man_[s] != man) {
        mind_[s] = concepts::MarkingMind{concepts::MarkKind::ManOriented, static_cast<core::SlotIndex>(man), Vec2{}};
        mind_man_[s] = man;
    }
    return mind_[s].think(world, v.slot, v.sg);
}

const ActingState* DefendingBlock::holdBlockSpot() { return &kHold; }
const ActingState* DefendingBlock::pressBall() { return &kPress; }
const ActingState* DefendingBlock::chaseBall() { return &kChase; }
const ActingState* DefendingBlock::markMan() { return &kMark; }
const ActingState* DefendingBlock::doubleTeamBall() { return &kDoubleTeam; }

void BlockParams::configure(const core::ModelParams& p) {
    static const int kLine[5] = {-5600, -3500, -800, 2400, 5400};   // G5.52, DFL spell offsets (m x1000)
    static const char* const kLq[5] = {"p10", "p25", "p50", "p75", "p90"};
    for (int k = 0; k < 5; ++k) line_q[k] = p.fixed(("physics.block.line_" + std::string(kLq[k])).c_str(), kLine[k]);
    plan_contain_tackle = p.fixed("physics.plan.contain_tackle", 1000);
    for (int t = 0; t < 2; ++t) {
        plan_stand_off_x[t] = p.fixed("plan.t" + std::to_string(t) + ".stand_off_x", 1000);
        dp_reach_m = p.fixed("physics.pieces.go_reach_m", 8000);
        dp_any[t] = false;
        for (int sit = 0; sit < kDpSit; ++sit) {
            const int r = sit / 12, z = (sit / 4) % 3, l = (sit / 2) % 2, m = sit % 2;
            const std::string b = "dpiece.t" + std::to_string(t) + ".";
            const std::string k = std::to_string(r) + "_" + std::to_string(z) + "_" + std::to_string(l) + "_" + std::to_string(m);
            for (int o = 0; o < 6; ++o) {
                const auto v = p.milli(b + "go_" + k + "_" + std::to_string(o), 0);
                dp_p[t][sit * 6 + o] = static_cast<std::uint16_t>(v < 0 ? 0 : v > 1000 ? 1000 : v);
                dp_any[t] = dp_any[t] || v > 0;
            }
            const auto h = p.milli(b + "hold_" + k, 0);
            dp_p[t][kDpSit * 6 + sit] = static_cast<std::uint16_t>(h < 0 ? 0 : h > 1000 ? 1000 : h);
            dp_any[t] = dp_any[t] || h > 0;
            for (int o = 0; o < 6; ++o) {   // mig 5138: two-sided — the role that presses LESS than the league here
                const auto v = p.milli(b + "less_" + k + "_" + std::to_string(o), 0);
                dp_p[t][kDpLess + sit * 6 + o] = static_cast<std::uint16_t>(v < 0 ? 0 : v > 1000 ? 1000 : v);
                dp_any[t] = dp_any[t] || v > 0;
            }
        }
        double_team.team_share[t] = p.fixed("plan.t" + std::to_string(t) + ".double_team", 0);
        no_close_down[t] = 0;
        for (int k = 0; k < 32; ++k)
            if (p.fixed("pieces.t" + std::to_string(t) + ".slot" + std::to_string(k) + ".missing_190", 0).raw > 0) no_close_down[t] |= 1u << k;
        plan_engage_m[t] = p.fixed("plan.t" + std::to_string(t) + ".engage_m", 0);
        plan_shift_m[t] = p.fixed("plan.t" + std::to_string(t) + ".line_shift_m", 0);
        for (int n = 1; n <= 11; ++n) {
            plan_trigger[t][n] = plan_shadow[t][n] = 0;
            for (int m = 1; m <= 11; ++m) {
                const std::string k = "plan.t" + std::to_string(t) + ".";
                const std::string nm = std::to_string(n) + "_" + std::to_string(m);
                if (p.fixed(k + "trigger_" + nm, 0).raw > 0) plan_trigger[t][n] |= static_cast<std::uint16_t>(1u << m);
                if (p.fixed(k + "shadow_" + nm, 0).raw > 0) plan_shadow[t][n] |= static_cast<std::uint16_t>(1u << m);
            }
        }
    }
    // G5.70 (§8.171): each FORWARD's own offset off his role's spot, one roll a spell of theirs —
    // DFL (benchmarks_tracking_blockspread.py), net of the block's own offset (line_q), m x1000;
    // with the ball 20 m+ out (man_*) and inside 20 m of our goal (man_near_*), where one stays up
    // and another drops in. Defenders (CB / FB / DM) are 0: their real spread is who they mark,
    // which the block doesn't model — a random roll there is holes, not marking (the rows exist).
    static const int kMan[kRoleCount][5] = {{0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0},
                                            {-7300, -4000, -400, 3500, 7700}, {-7500, -3100, 800, 5200, 9600}, {-8500, -4100, 200, 3400, 6500}};
    static const int kManNear[kRoleCount][5] = {{0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0},
                                                {-9300, -5800, -1000, 5000, 12700}, {-8700, -5300, -300, 5400, 12300}, {-15900, -6800, 3600, 9600, 13200}};
    for (int r = 0; r < kRoleCount; ++r)
        for (int k = 0; k < 5; ++k) {
            man_q[r][k] = p.fixed((std::string("physics.block.man_") + kLq[k] + "_" + kRoleKey[r]).c_str(), kMan[r][k]);
            man_near_q[r][k] = p.fixed((std::string("physics.block.man_near_") + kLq[k] + "_" + kRoleKey[r]).c_str(), kManNear[r][k]);
        }
    for (int r = 0; r < kRoleCount; ++r)
        for (int b = 0; b < kBandCount; ++b) {
            const std::string key = std::string("physics.block.") + kRoleKey[r] + "_" + std::to_string(b * 10 + 5);
            spot[r][b] = p.fixed(key, std::int64_t{kRealSpotDm[r][b]} * 100);
            width[r][b] = p.fixed(std::string("physics.block.w_") + kRoleKey[r] + "_" + std::to_string(b * 10 + 5), kRealWidthPm[r][b]);
        }
    // Real (DFL, the nearest defender to the man on the ball): p25 / median / p75 m.
    static const int kOff[5][3] = {{1200, 2100, 3600}, {1700, 3000, 4800}, {2000, 3900, 6600},
                                   {2800, 5500, 9200}, {3700, 8000, 13300}};
    static const char* kQ[3] = {"p25", "p50", "p75"};
    for (int b = 0; b < 5; ++b)
        for (int k = 0; k < 3; ++k)
            stand_off[b][k] = p.fixed((std::string("physics.press.stand_off_") + std::to_string(b) + "_" + kQ[k]).c_str(), kOff[b][k]);
    for (int r = 0; r < kRoleCount; ++r) wide_up[r] = p.fixed((std::string("physics.block.wide_up_") + kRoleKey[r]).c_str(), 0);   // G5.219 (§8.325)
    for (int r = 0; r < kRoleCount; ++r) squeeze[r] = p.fixed((std::string("physics.block.squeeze_") + kRoleKey[r]).c_str(), 0);   // G5.221 (§8.327), m/s
    squeeze_max_s = p.fixed("physics.block.squeeze_max_s", 7000);
    for (int r = 0; r < kRoleCount; ++r) stay_up[r] = p.fixed((std::string("physics.recover.stay_up_") + kRoleKey[r]).c_str(), 0);   // 12/04
    stay_up_ticks = static_cast<std::uint32_t>((p.fixed("physics.recover.stay_up_s", 5000) * Fixed64::fromInt(30)).raw >> Fixed64::FRAC_BITS);
    for (int w = 0; w < 2; ++w)   // G5.218 (§8.324): 0 = no row = the 70+ band's
        for (int k = 0; k < 3; ++k) stand_off_deep[w][k] = p.fixed((std::string("physics.press.stand_off_deep_") + (w ? "w_" : "c_") + kQ[k]).c_str(), 0);
    // Real (DFL, benchmarks_tracking_cover.py): the two CBs' depth gap by the ball's band, mm.
    static const int kStagger[kBandCount] = {3200, 2800, 2800, 2800, 3000, 2800, 2800, 2900, 2800, 3700};
    for (int b = 0; b < kBandCount; ++b)
        stagger[b] = p.fixed(std::string("physics.block.stagger_") + std::to_string(b * 10 + 5), kStagger[b]);
    FH_BEHAVIOUR(mark_tighten_near_goal);
    {   // G5.72 (§8.173): marking radius / stand-off by the attacker's m off our goal, mm [FH, fitted]
        static const int kR[4] = {12000, 8000, 8000, 6000}, kD[4] = {1500, 3000, 3000, 4000};
        for (int b = 0; b < 4; ++b) {
            mark_r[b] = p.fixed(("physics.block.mark_r_" + std::to_string(b)).c_str(), kR[b]);
            mark_d[b] = p.fixed(("physics.block.mark_d_" + std::to_string(b)).c_str(), kD[b]);
        }
    }
    mark_mind = p.fixed("physics.mark.mind", 0).raw > 0;   // the marking mind — no row = off
    mark_own = p.fixed("physics.mark.own", 0).raw > 0;                 // 12/04 slice 3: each man picks his own man (0 = the team's greedy)
    mark_own_margin = p.fixed("physics.mark.own_margin_m", 1000);    // ... a mate this much nearer to him "has him"
    press_hold = p.fixed("physics.pressdist.hold", 0);     // stay in pressing distance — no row = 0 = read only
    shadow_press = p.fixed("physics.shadow.press", 0);     // press on the cover shadow — no row = 0 = read only
    double_team.share = p.fixed("physics.press.double_team", 0);   // double-team — no row = 0 = read only
    double_team.trap_m = p.fixed("physics.press.double_team_trap_m", 12000);
    double_team.presser_m = p.fixed("physics.press.double_team_presser_m", 5000);
    double_team.join_m = p.fixed("physics.press.double_team_join_m", 15000);
    double_team.inside_m = p.fixed("physics.press.double_team_inside_m", 1500);
    switch_m = p.fixed("physics.press.switch_m", 2000);
    depth_now = p.fixed("physics.block.depth_now", 1000).raw > 0;   // G5.162 (§8.267), default on
    gs_r = p.fixed("physics.block.gs_r", 0);   // G5.85 (§8.186) [FH]: built, left OFF — no row = off (mm)
    gs_w = p.fixed("physics.block.gs_w", 10000);
    gs_m = p.fixed("physics.block.gs_m", 1000);
    contest_min_z = p.fixed("physics.block.contest_min_z_m", 300);
    contest_close = p.fixed("physics.block.contest_close_race", 1000).raw > 0;   // G5.152 (§8.257): a close race for their high ball is contested, not pressed   // G5.151 (§8.256): from the launch, not head height (1.5)
    {   // G5.82 (§8.183): s -> ticks; negative = off
        const Fixed64 m = p.fixed("physics.block.their_pass_margin_s", 0);
        their_pass_margin = m.raw < 0 ? -1 : static_cast<int>((m * Fixed64::fromInt(30)).raw >> Fixed64::FRAC_BITS);
    }
    keeper_call_lead = static_cast<int>(p.integer("physics.keeper.call_lead_ticks", -1));   // 12/01: the keeper's call
    keeper_air_claim_m = p.fixed("physics.keeper.air_claim_m", -1000);   // 12/02: his claim zone for a ball in the air; -1 = off
    {   // G5.99 (§8.200): s -> ticks; 0 = go whenever first (as before)
        const Fixed64 m = p.fixed("physics.block.cut_margin_s", 0);
        cut_margin = m.raw <= 0 ? 0 : static_cast<int>((m * Fixed64::fromInt(30)).raw >> Fixed64::FRAC_BITS);
    }
    press_on_pass = p.fixed("physics.press.on_pass", 1000).raw > 0;
    engage_cover = p.fixed("physics.press.engage_cover", 0); engage_cover_m = p.fixed("physics.press.engage_cover_m", 5000);
    pinned_scale = p.fixed("physics.press.pinned_scale", 0); pinned_m = p.fixed("physics.press.pinned_m", 5000);
    tackle_per_s = p.fixed("physics.press.tackle_per_s", 750);   // G5.147 (§8.251) fit: 0.5 → 0.75 = StatsBomb fouls 12.5 + tackle duels 20.3 a team-match
}

void DefendingBlock::assign(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                            const std::vector<Role>& role_of_slot, const Reads::FlightRead& fr, int restart_taker) {
    const auto& ball = world.ball();
    const bool live = inPlay(world);
    {   // G5.52: their live spell on the ball (as Possession's, from the other side)
        const bool theirs = (ball.owner ? team_of_slot[*ball.owner] != team : world.lastTouchTeam() != team) &&
                            world.restartTeam() == 0xFF && world.outStage() == 0;
        if (theirs && !their_had_[team & 1]) their_won_[team & 1] = world.tickCount();
        their_had_[team & 1] = theirs;
        // G5.221 (§8.327): since when their ball has been deep (70 m+ off our line) and by a touchline (20.16 m+)
        const Fixed64 sgd = world.attackDir(team);
        const bool dw = theirs && world.pitchHalfX() + ball.pos.x * sgd >= Fixed64::fromInt(70) && math::fx_abs(ball.pos.y) >= world.pitch().penaltyAreaHalfWidth();
        if (!dw) dw_since_[team & 1] = 0; else if (dw_since_[team & 1] == 0) dw_since_[team & 1] = world.tickCount() ? world.tickCount() : 1;
    }
    // The nearest outfielder to the ball, held until another is switch_m nearer.
    auto nearest = [&](int held) {
        int best = -1; Fixed64 bd{};
        for (std::uint8_t j = 0; j < world.playerCount(); ++j) {
            if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
            if (team_of_slot[j] != team || world.isKeeper(j)) continue;
            const Fixed64 d = distSq(world.player(j).pos, ball.pos);
            if (best < 0 || d < bd) { best = j; bd = d; }
        }
        if (held >= 0 && held != best && team_of_slot[held] == team && !world.isKeeper(static_cast<std::uint8_t>(held))) {
            const Fixed64 dk = math::fx_sqrt(distSq(world.player(static_cast<std::uint8_t>(held)).pos, ball.pos));
            if (dk < math::fx_sqrt(bd) + params_.switch_m) return held;
        }
        return best;
    };
    int& ch = chaser_[team & 1];
    int press_to = -1;   // G5.82: their receiver, when nobody of ours chases their pass
    if (live && !ball.owner && fr.live) {
        // Our pass (G4.81): the man it's for meets it; the rest let it run —
        // unless they get there first, when our first man goes too.
        FH_BEHAVIOUR(recv_pass_is_his);
        const int to = ball.pass_to < world.playerCount() && team_of_slot[ball.pass_to] == team &&
                               world.lastTouchTeam() == team ? static_cast<int>(ball.pass_to) : -1;
        const int theirs = fr.first[team ^ 1];
        const bool their_pass = world.lastTouchTeam() != team && ball.pass_to < world.playerCount() && team_of_slot[ball.pass_to] != team;
        if (to >= 0 && fr.tick[to] >= 0 && (theirs < 0 || fr.tick[to] <= fr.tick[theirs])) ch = to;
        // G5.82 (§8.183): their pass, their man first to it by more than the margin — nobody of
        // ours chases it; each keeps his job (mark, block spot) and the presser steps to the man
        // once it is his. Real receivers of a 10-30 m pass have a man of ours inside 3 m at the
        // touch 5-10% (DFL, benchmarks_tracking_firsttouch.py RECEIVER SPACE); our first man ran
        // to where HE could first take it — down the line past their receiver, onto him — 22-28%.
        else if (params_.their_pass_margin >= 0 && their_pass && theirs >= 0 && fr.tick[theirs] >= 0 &&
                 (fr.first[team] < 0 || fr.tick[fr.first[team]] < 0 || fr.tick[fr.first[team]] > fr.tick[theirs] + params_.their_pass_margin ||
                  fr.tick[fr.first[team]] + params_.cut_margin > fr.tick[theirs])) {
            FH_BEHAVIOUR(def_hold_job_on_their_pass);
            FH_BEHAVIOUR(def_cut_out_their_pass);
            ch = -1; press_to = theirs;
        }
        else if (fr.first[team] >= 0) ch = fr.first[team];
        // Nobody of ours can get there inside the race read's horizon (a ball come
        // to rest far from everyone): our nearest goes — else it sat there for good.
        else ch = nearest(ch);
        // 12/01 (physics.keeper.call_lead_ticks): the race read put our keeper first to a ball in the air by a tick and he
        // was the team's man for it — keepers first to 42 % of crosses (real 11 %, benchmarks_keeper_claims.py). A keeper
        // comes only when it is clearly his: first by call_lead over our best outfielder, else that outfielder goes.
        if (params_.keeper_call_lead >= 0 && ch >= 0 && world.isKeeper(static_cast<std::uint8_t>(ch)) && ch != to &&
            ball.pos.z > Fixed64::one() && fr.tick[ch] >= 0) {
            FH_BEHAVIOUR(keeper_call);
            int bo = -1;
            for (std::uint8_t j = 0; j < world.playerCount(); ++j)
                if (!world.sentOff(j) && team_of_slot[j] == team && !world.isKeeper(j) && j < fr.tick.size() && fr.tick[j] >= 0 &&
                    (bo < 0 || fr.tick[j] < fr.tick[bo])) bo = j;
            if (bo >= 0 && fr.tick[ch] + params_.keeper_call_lead > fr.tick[bo]) ch = bo;
        }
        // 12/02 (physics.keeper.air_claim_m): a ball in the air (> 1 m) is the keeper's only where he would take it within
        // air_claim_m of his own line; further out, our first outfielder goes (none in time: our nearest). Real keepers touched 5.5 % of the crosses they
        // took 9 yd+ out (StatsBomb PL 15/16, 34 of 618); ours met them high and early on the way down, 40-54 % that far out,
        // after 5-8 m runs out to the penalty spot (GAME_KEEPER_TRACE). -1 = off.
        if (params_.keeper_air_claim_m.raw >= 0 && ch >= 0 && world.isKeeper(static_cast<std::uint8_t>(ch)) && ch != to &&
            ball.pos.z > Fixed64::one() && static_cast<std::size_t>(ch) < fr.at.size()) {
            FH_BEHAVIOUR(keeper_claim_zone);
            const Fixed64 sgk = world.attackDir(team);
            if (world.pitchHalfX() + fr.at[ch].x * sgk > params_.keeper_air_claim_m) {
                int bo = -1;
                for (std::uint8_t j = 0; j < world.playerCount(); ++j)
                    if (!world.sentOff(j) && team_of_slot[j] == team && !world.isKeeper(j) && j < fr.tick.size() && fr.tick[j] >= 0 &&
                        (bo < 0 || fr.tick[j] < fr.tick[bo])) bo = j;
                // 12/02: nobody of ours gets there in the read's horizon — still not his: our nearest outfielder goes (as for a
                // ball nobody reaches). Before, the keeper kept it and ran 7-10 m out for it (GAME_KEEPER_TRACE, zone at 6 m).
                ch = bo >= 0 ? bo : nearest(-1);
            }
        }
        // G5.71 (§8.172): their high ball, their man first to it — our nearest outfielder to
        // where he meets it goes there, to contest it in the air or be on him as it lands.
        // Without it our chaser ran to where HE could first take it, past their man: the
        // nearest of ours was 5.7 m off a high ball at head height in midfield (real 1.6),
        // aerial duels 18 a match (real 44), and their side kept the ball it had just won.
        FH_BEHAVIOUR(def_contest_high_ball);
        int& ct = contest_[team & 1];
        const int mine = fr.first[team];
        if (params_.contest_min_z.raw > 0 && world.lastTouchTeam() != team && ball.pos.z >= params_.contest_min_z &&
            theirs >= 0 && fr.tick[theirs] >= 0 && (mine < 0 || fr.tick[mine] < 0 || fr.tick[theirs] < fr.tick[mine] ||
                                                    (params_.contest_close && press_to >= 0))) {
            const Vec2 at = fr.at[theirs];
            const Vec3 at3{at.x, at.y, Fixed64::zero()};
            int best = -1; Fixed64 bd{};
            for (std::uint8_t j = 0; j < world.playerCount(); ++j) {
                if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
                if (team_of_slot[j] != team || world.isKeeper(j)) continue;
                const Fixed64 d = distSq(world.player(j).pos, at3);
                if (best < 0 || d < bd) { best = j; bd = d; }
            }
            if (ct >= 0 && ct != best && team_of_slot[ct] == team && !world.isKeeper(static_cast<std::uint8_t>(ct)) &&
                math::fx_sqrt(distSq(world.player(static_cast<std::uint8_t>(ct)).pos, at3)) < math::fx_sqrt(bd) + params_.switch_m) best = ct;
            ct = best; contest_at_[team & 1] = at;
            if (best >= 0) ch = best;
        } else ct = -1;
    } else if (live && !ball.owner) {
        ch = nearest(ch);
    } else if (world.restartTeam() == team && world.outStage() == 0 && !ball.owner) {
        // Our dead ball: a held one (throw, goal kick, corner) is its taker's
        // (restartTaker, at its spot); a kick-off or free kick, the nearest man.
        ch = world.heldRestart() ? restart_taker : nearest(ch);
    } else ch = -1;
    if (!(live && !ball.owner && fr.live)) contest_[team & 1] = -1;
    int& pr = presser_[team & 1];
    press_flight_[team & 1] = false;
    contain_[team & 1] = false;
    if (live && !ball.owner && press_to >= 0 && params_.press_on_pass && contest_[team & 1] < 0) {
        FH_BEHAVIOUR(def_press_on_pass);
        // G5.82 (§8.183): our nearest to where their man meets it, held until another is switch_m nearer
        const Vec2 at = fr.at[press_to];
        const Vec3 at3{at.x, at.y, Fixed64::zero()};
        int best = -1; Fixed64 bd{};
        for (std::uint8_t j = 0; j < world.playerCount(); ++j) {
            if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
            if (team_of_slot[j] != team || world.isKeeper(j)) continue;
            const Fixed64 d = distSq(world.player(j).pos, at3);
            if (best < 0 || d < bd) { best = j; bd = d; }
        }
        if (pr >= 0 && pr != best && team_of_slot[pr] == team && !world.isKeeper(static_cast<std::uint8_t>(pr)) &&
            math::fx_sqrt(distSq(world.player(static_cast<std::uint8_t>(pr)).pos, at3)) < math::fx_sqrt(bd) + params_.switch_m) best = pr;
        FH_BEHAVIOUR(press_pick_one_nearest);
        pr = best; press_at_[team & 1] = at; press_flight_[team & 1] = best >= 0;
    } else if (!live || !ball.owner || team_of_slot[*ball.owner] == team) {
        pr = -1;
    }
    // Mig 5088 / 5095: the plan's line of engagement — their man on the ball nearer his own goal than it, and the
    // presser contains instead of engaging (a mid block lets their centre-backs play; Klopp's engages from their box).
    else {
        FH_BEHAVIOUR(press_plan_line_of_engagement);
        // Mig 5090: the plan's press trigger — their man with that number receives, and the one of ours whose
        // pressTrigger names him goes (the nearest such), behind the line of engagement too: Klopp's wingers on
        // their centre-backs, a generic winger on their full-back.
        FH_BEHAVIOUR(press_plan_trigger);
        int trig = -1;
        const int cn = numberOf(static_cast<int>(*ball.owner));
        if (cn >= 1 && cn <= 11) {
            Fixed64 bd{};
            const Vec3 bp{ball.pos.x, ball.pos.y, Fixed64::zero()};
            for (std::uint8_t j = 0; j < world.playerCount(); ++j) {
                if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
                if (team_of_slot[j] != team || world.isKeeper(j)) continue;
                const int jn = numberOf(j);
                if (jn < 1 || jn > 11 || !(params_.plan_trigger[team & 1][jn] & (1u << cn))) continue;
                const Fixed64 d = distSq(world.player(j).pos, bp);
                if (trig < 0 || d < bd) { trig = j; bd = d; }
            }
        }
        // Behind the line (owner 11/28, evaluation fix a): a real mid block still pressures — DFL counts 91 a team-match
        // on a man in his own half — it just doesn't commit. So the nearest still closes him down at the fitted
        // stand-off, but CONTAINS: no tackle until he crosses the line (PressBall). Was: nobody went (66 v 91).
        const bool behind = params_.plan_engage_m[team & 1].raw > 0 &&
                            world.pitchHalfX() - ball.pos.x * (world.attackDir(team)) < params_.plan_engage_m[team & 1];
        if (trig >= 0) pr = trig;
        else pr = nearest(pr);
        contain_[team & 1] = behind && trig < 0;
    }
    if (params_.dp_any[team & 1]) dataPieces(team, world, team_of_slot, role_of_slot, pr);
    // Mig 5125 (docs/game-brains.md step 4): the man picked to press does not hold the close-down piece — he does not go,
    // and nobody goes in his place (the owner's striker: "just do nothing when cb has ball"). His normal job runs.
    if (pr >= 0 && params_.no_close_down[team & 1]) {
        FH_BEHAVIOUR(piece_press_not_held);
        int k = 0;
        for (int j = 0; j < pr; ++j) if (team_of_slot[j] == team) ++k;
        if ((params_.no_close_down[team & 1] >> k) & 1u) { pr = -1; contain_[team & 1] = false; press_flight_[team & 1] = false; }
    }
    assignCover(team, world, team_of_slot, role_of_slot);
}


// Mig 5132 — the club's mined pieces (its 2015/16 manager's patterns): the moment their man receives (a new spell of
// his), read the situation the way the miner did — his role, the zone and lane from HIS side, settled or just won — and
// roll once: HOLD (nobody goes for 3 s) or GO (our nearest man of the piece's role, already near the ball, goes to
// him), each only as often as the team did it ABOVE the league (game_team_engine_pieces). Counts every chance, every
// firing and every ball won back within 5 s for the report back (GameServer → game_piece_engine_usage).
// Mig 5138 — TWO-SIDED: LESS pieces, rolled at the same moment per role: where the side pressed with that position
// clearly less than the league, our man picked to press — if he is of that position — stands off for 3 s and nobody goes
// in his place (counted fired the first tick it bites). Mig 5137 found one-sided pieces push a deep side to press higher.
void DefendingBlock::dataPieces(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                                const std::vector<Role>& role_of_slot, int& pr) {
    FH_BEHAVIOUR(piece_data_go);
    FH_BEHAVIOUR(piece_data_hold);
    FH_BEHAVIOUR(piece_data_less);
    const int t = team & 1;
    const auto& ball = world.ball();
    const std::uint64_t now = world.tickCount();
    const int owner_team = ball.owner ? static_cast<int>(team_of_slot[*ball.owner]) : -1;
    if (owner_team >= 0 && owner_team != static_cast<int>(team) && last_owner_team_ != owner_team) their_won_at_[t] = now;
    if (owner_team >= 0) last_owner_team_ = owner_team;
    // won back within 5 s of a firing
    if (dp_fired_key_[t] >= 0) {
        if (owner_team == static_cast<int>(team) && now - dp_fired_at_[t] <= 150) { ++dp_won_[t][static_cast<std::size_t>(dp_fired_key_[t])]; dp_fired_key_[t] = -1; }
        else if (now - dp_fired_at_[t] > 150) dp_fired_key_[t] = -1;
    }
    if (!inPlay(world) || owner_team < 0 || owner_team == static_cast<int>(team) || world.isKeeper(*ball.owner)) {
        if (owner_team == static_cast<int>(team)) { dp_go_[t] = -1; dp_hold_[t] = false; }
        return;
    }
    const int car = static_cast<int>(*ball.owner);
    const std::uint64_t got = world.ownedAtTick();
    if (dp_owner_[t] != car || dp_tick_[t] != got) {   // their man just received: a new spell
        dp_owner_[t] = car; dp_tick_[t] = got; dp_go_[t] = -1; dp_hold_[t] = false; dp_less_mask_[t] = 0; dp_less_done_[t] = 0;
        const auto& cp = world.player(*ball.owner).pos;
        const Fixed64 csg = world.attackDir(static_cast<std::uint8_t>(owner_team));       // he attacks +x when his team is 0
        const Fixed64 from_own = cp.x * csg + world.pitchHalfX();                      // metres from HIS goal line
        const int r = static_cast<int>(role_of_slot[static_cast<std::size_t>(car)]);
        const int z = from_own < Fixed64::fromInt(35) ? 0 : from_own < Fixed64::fromInt(70) ? 1 : 2;
        const int l = math::fx_abs(cp.y) > world.pitch().penaltyAreaHalfWidth() ? 1 : 0;
        const int m = now - their_won_at_[t] <= 150 ? 1 : 0;
        const int sit = ((r * 3 + z) * 2 + l) * 2 + m;
        dp_owner_sit_[t] = sit;
        const int hk = BlockParams::kDpSit * 6 + sit;
        for (int o = 0; o < 6; ++o) if (params_.dp_p[t][sit * 6 + o]) ++dp_chances_[t][static_cast<std::size_t>(sit * 6 + o)];
        if (params_.dp_p[t][hk]) ++dp_chances_[t][static_cast<std::size_t>(hk)];
        const auto roll = [&](std::uint8_t ch) {
            return ((core::detNoise(match_seed_, got, static_cast<std::uint8_t>(car), ch) + Fixed64::one()) * Fixed64::fromFraction(1, 2)).raw
                   * 1000 / Fixed64::one().raw;   // 0 … 999
        };
        for (int o = 0; o < 6; ++o) {   // mig 5138: the LESS rolls, one per role (own noise channel each)
            const int lk = BlockParams::kDpLess + sit * 6 + o;
            if (!params_.dp_p[t][lk]) continue;
            ++dp_chances_[t][static_cast<std::size_t>(lk)];
            if (roll(static_cast<std::uint8_t>(160 + 6 * t + o)) < params_.dp_p[t][lk]) dp_less_mask_[t] |= static_cast<std::uint8_t>(1u << o);
        }
        if (params_.dp_p[t][hk] && roll(static_cast<std::uint8_t>(140 + t)) < params_.dp_p[t][hk]) {
            dp_hold_[t] = true; ++dp_fired_[t][static_cast<std::size_t>(hk)]; dp_fired_key_[t] = hk; dp_fired_at_[t] = now;
        } else {
            const std::int64_t u = roll(static_cast<std::uint8_t>(150 + t));
            std::int64_t acc = 0;
            for (int o = 0; o < 6; ++o) {
                const int gk = sit * 6 + o;
                if (!params_.dp_p[t][gk]) continue;
                acc += params_.dp_p[t][gk];
                if (u >= acc) continue;
                int best = -1; Fixed64 bd{};
                const Vec3 bp{ball.pos.x, ball.pos.y, Fixed64::zero()};
                for (std::uint8_t j = 0; j < world.playerCount(); ++j) {
                    if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
                    if (team_of_slot[j] != team || world.isKeeper(j) || static_cast<int>(role_of_slot[j]) != o) continue;
                    const Fixed64 d = distSq(world.player(j).pos, bp);
                    if (d > params_.dp_reach_m * params_.dp_reach_m) continue;   // already near the ball (11/29: 25 m dragged men across — holes, goals 2.4 → 3.2)
                    if (best < 0 || d < bd) { best = j; bd = d; }
                }
                if (best >= 0) { dp_go_[t] = best; ++dp_fired_[t][static_cast<std::size_t>(gk)]; dp_fired_key_[t] = gk; dp_fired_at_[t] = now; }
                break;
            }
        }
    }
    if (dp_hold_[t] && now - dp_tick_[t] < 90) pr = -1;
    else if (dp_go_[t] >= 0) pr = dp_go_[t];
    else if (pr >= 0 && dp_less_mask_[t] && now - dp_tick_[t] < 90) {
        const int o = static_cast<int>(role_of_slot[static_cast<std::size_t>(pr)]);
        if (o >= 0 && o < 6 && ((dp_less_mask_[t] >> o) & 1u)) {
            if (!((dp_less_done_[t] >> o) & 1u)) {
                const int lk = BlockParams::kDpLess + (dp_owner_sit_[t]) * 6 + o;
                dp_less_done_[t] |= static_cast<std::uint8_t>(1u << o);
                ++dp_fired_[t][static_cast<std::size_t>(lk)]; dp_fired_key_[t] = lk; dp_fired_at_[t] = now;
            }
            pr = -1;
        }
    }
}

namespace {
int markBand(Fixed64 off_goal) {
    return off_goal < Fixed64::fromInt(18) ? 0 : off_goal < Fixed64::fromInt(35) ? 1 : off_goal < Fixed64::fromInt(52) ? 2 : 3;
}
}  // namespace

// G5.72 (§8.173): who marks whom. In play, their ball (on it, or loose after their touch): every
// pair of our marking man (CB / FB / DM, not the chaser / presser / contester) and their outfielder
// (not the carrier — the presser has him) within mark_r of our man's block spot (his zone); nearest
// in fact first, one marker a man, one man a marker; a pair already on counts switch_m nearer than
// it is and holds to mark_r + 2·switch_m (held).
void DefendingBlock::assignMarks(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                                 const std::vector<Vec2>& spot_of, const std::vector<bool>& marks) {
    FH_BEHAVIOUR(mark_pickup_in_zone);
    int* mk = mark_[team & 1];
    const auto& ball = world.ball();
    const bool theirs = inPlay(world) && (ball.owner ? team_of_slot[*ball.owner] != team : world.lastTouchTeam() != team && world.lastTouchTeam() <= 1);
    int prev[32];
    for (int j = 0; j < 32; ++j) { prev[j] = mk[j]; mk[j] = -1; }
    if (!theirs || params_.mark_r[0].raw <= 0) return;
    const Fixed64 hx = world.pitchHalfX();
    const Fixed64 sg = world.attackDir(team);   // our attack direction
    struct Pair { Fixed64 cost; int d, a; };
    std::vector<Pair> pairs;
    const int t = team & 1;
    for (std::uint8_t d = 0; d < world.playerCount() && d < 32; ++d) {
        if (world.sentOff(d)) continue;   // Law 12.4: he has left the field
        if (team_of_slot[d] != team || world.isKeeper(d) || d >= marks.size() || !marks[d]) continue;
        if (d == chaser_[t] || d == presser_[t] || d == contest_[t]) continue;
        for (std::uint8_t a = 0; a < world.playerCount() && a < 32; ++a) {
            if (world.sentOff(a)) continue;   // Law 12.4: he has left the field
            if (team_of_slot[a] == team || world.isKeeper(a) || (ball.owner && *ball.owner == a)) continue;
            const auto& ap = world.player(a).pos;
            const Fixed64 r = params_.mark_r[markBand(hx + ap.x * sg)];
            if (r.raw <= 0) continue;
            const Fixed64 dist = math::length(Vec2{ap.x - spot_of[d].x, ap.y - spot_of[d].y});
            if (dist >= (prev[d] == a ? r + params_.switch_m * 2 : r)) continue;   // a man already marked is kept a little further
            // In his zone by the spot; who takes him by where our men actually are (the spot slides with the
            // ball — by it, a man 15 m off got him and the mark jumped between men every few ticks).
            const auto& dp = world.player(d).pos;
            const Fixed64 real = math::length(Vec2{ap.x - dp.x, ap.y - dp.y});
            pairs.push_back({prev[d] == a ? real - params_.switch_m : real, d, a});
        }
    }
    if (params_.mark_own) {
        // 12/04 slice 3, HIS copy of his job (game/CONCEPTS.md "The player's brain" slice 3): each man picks alone, from
        // what he can see — never the others' picks. An attacker a mate stands own_margin_m nearer to looks taken ("he has
        // him"); of the rest, his nearest (his own man kept: -switch_m). Two who both think they have him, or each thinking
        // the other has, leave a duplicate or a gap — as on a real pitch. physics.mark.own; 0 = the team's greedy below.
        FH_BEHAVIOUR(mark_pick_own);
        bool elig[32] = {};
        for (const auto& pr : pairs) elig[pr.d] = true;
        for (const auto& pr : pairs) {
            const auto& ap = world.player(static_cast<std::uint8_t>(pr.a)).pos;
            const auto& dp = world.player(static_cast<std::uint8_t>(pr.d)).pos;
            const Fixed64 mine = math::length(Vec2{ap.x - dp.x, ap.y - dp.y});
            bool his = false;
            for (int m = 0; m < 32 && !his; ++m) {
                if (!elig[m] || m == pr.d) continue;
                const auto& mp = world.player(static_cast<std::uint8_t>(m)).pos;
                his = math::length(Vec2{ap.x - mp.x, ap.y - mp.y}) + params_.mark_own_margin < mine;
            }
            if (his) continue;
            if (mk[pr.d] < 0) { mk[pr.d] = pr.a; continue; }
            // keep the cheaper (pairs carry his cost: real distance, his own man -switch_m)
            for (const auto& q : pairs)
                if (q.d == pr.d && q.a == mk[pr.d]) { if (pr.cost < q.cost || (pr.cost == q.cost && pr.a < q.a)) mk[pr.d] = pr.a; break; }
        }
        return;
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.cost.raw != y.cost.raw ? x.cost.raw < y.cost.raw : (x.d != y.d ? x.d < y.d : x.a < y.a); });
    bool taken[32] = {};
    for (const auto& pr : pairs)
        if (mk[pr.d] < 0 && !taken[pr.a]) { mk[pr.d] = pr.a; taken[pr.a] = true; }
}

Vec2 DefendingBlock::markPoint(std::uint8_t team, int man, const core::World& world) const {
    const Fixed64 hx = world.pitchHalfX();
    const Fixed64 sg = world.attackDir(team);
    const auto& ap = world.player(static_cast<std::uint8_t>(man)).pos;
    const Vec2 to_goal{-sg * hx - ap.x, -ap.y};
    const Fixed64 len = math::length(to_goal);
    const Fixed64 d = params_.mark_d[markBand(hx + ap.x * sg)];
    if (len <= d) return Vec2{ap.x, ap.y};
    return Vec2{ap.x + to_goal.x * d / len, ap.y + to_goal.y * d / len};
}

// G5.41 (§8.141): with exactly two CBs on, the one nearer their most advanced
// outfielder is the deeper of the pair (he goes with the man who threatens the
// space behind; his partner stands higher), held until the other is switch_m
// nearer. Real (DFL): the pair stands ~2.8 m apart in depth at every band; the
// deeper man is the far one from the ball only half the time — not a side rule.
void DefendingBlock::assignCover(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                                 const std::vector<Role>& role_of_slot) {
    FH_BEHAVIOUR(block_cover);
    int& dc = deep_cb_[team & 1];
    int& oc = other_cb_[team & 1];
    int cb[2] = {-1, -1}, n = 0;
    for (std::uint8_t j = 0; j < world.playerCount() && j < role_of_slot.size(); ++j)
        if (!world.sentOff(j) && team_of_slot[j] == team && !world.isKeeper(j) && role_of_slot[j] == Role::CB) { if (n < 2) cb[n] = j; ++n; }
    if (n != 2) { dc = oc = -1; return; }
    const Fixed64 sg = world.attackDir(team);   // our attack direction
    int front = -1; Fixed64 fx{};
    for (std::uint8_t j = 0; j < world.playerCount(); ++j) {
        if (world.sentOff(j)) continue;   // Law 12.4: he has left the field
        if (team_of_slot[j] == team || world.isKeeper(j)) continue;
        const Fixed64 x = world.player(j).pos.x * sg;   // smaller = nearer our goal
        if (front < 0 || x < fx) { front = j; fx = x; }
    }
    if (front < 0) { dc = oc = -1; return; }
    const Vec2 fp{world.player(static_cast<std::uint8_t>(front)).pos.x, world.player(static_cast<std::uint8_t>(front)).pos.y};
    const Fixed64 d0 = math::fx_sqrt(distSq(world.player(static_cast<std::uint8_t>(cb[0])).pos, Vec3{fp.x, fp.y, Fixed64::zero()}));
    const Fixed64 d1 = math::fx_sqrt(distSq(world.player(static_cast<std::uint8_t>(cb[1])).pos, Vec3{fp.x, fp.y, Fixed64::zero()}));
    int pick = d0 <= d1 ? cb[0] : cb[1];
    if (dc == cb[0] || dc == cb[1]) {   // held until the other is switch_m nearer
        const Fixed64 dk = dc == cb[0] ? d0 : d1, dn = dc == cb[0] ? d1 : d0;
        if (dn + params_.switch_m > dk) pick = dc;
    }
    dc = pick; oc = pick == cb[0] ? cb[1] : cb[0];
}

Vec2 DefendingBlock::spot(const PlayerView& v, const core::World& world) const {
    FH_BEHAVIOUR(block_spot);
    const Fixed64 hx = world.pitchHalfX();
    // the ball's metres off our own line, where it's going (G5.30) — or, G5.162 (§8.267) with depth_now, where it is:
    // the table is where real men stand with the ball still (G5.42); real ones trail a moving ball ~1 s, ours led it
    const Fixed64 off_line = hx + (params_.depth_now ? world.ball().pos.x : v.ball_to.x) * v.sg;
    Fixed64 x = bandLookup(params_.spot[static_cast<int>(v.role)], off_line);
    // G5.41: the pair's mean is the real CB spot; the deeper man half the gap below it.
    if (v.role == Role::CB) {
        const int t = v.team & 1;
        const Fixed64 half_gap = bandLookup(params_.stagger, off_line) * Fixed64::fromFraction(1, 2);
        if (deep_cb_[t] == v.slot) x -= half_gap;
        else if (other_cb_[t] == v.slot) x += half_gap;
    }
    FH_BEHAVIOUR(block_height_per_spell);
    {   // G5.52: the block's depth for their possession, one roll for the team
        const Fixed64 u = (core::detNoise(v.match_seed, their_won_[v.team & 1], v.team, 68) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        const Fixed64* q = params_.line_q;
        static const Fixed64 kAt[5] = {Fixed64::fromFraction(1, 10), Fixed64::fromFraction(1, 4), Fixed64::fromFraction(1, 2),
                                       Fixed64::fromFraction(3, 4), Fixed64::fromFraction(9, 10)};
        auto roll = [&](const Fixed64* qq, Fixed64 uu) {
            if (uu <= kAt[0]) return qq[0];
            for (int i = 0; i < 4; ++i)
                if (uu <= kAt[i + 1]) return qq[i] + (qq[i + 1] - qq[i]) * (uu - kAt[i]) / (kAt[i + 1] - kAt[i]);
            return qq[4];
        };
        Fixed64 off = roll(q, u);
        // Full from 18 m out, fading to nothing at 9 m [FH].
        if (off_line < Fixed64::fromInt(18))
            off = off_line <= Fixed64::fromInt(9) ? Fixed64::zero() : off * (off_line - Fixed64::fromInt(9)) / Fixed64::fromInt(9);
        x += off;
        // G5.70: and his own, one roll a man a spell (the tails held at p10 / p90), no fade:
        // the near-goal table inside 15 m, the far one from 25 m, blended between.
        FH_BEHAVIOUR(block_forward_offset_per_spell);
        const Fixed64 um = (core::detNoise(v.match_seed, their_won_[v.team & 1], v.slot, 71) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        const int ri = static_cast<int>(v.role);
        const Fixed64 far = roll(params_.man_q[ri], um), near = roll(params_.man_near_q[ri], um);
        const Fixed64 n15 = Fixed64::fromInt(15), n25 = Fixed64::fromInt(25);
        x += off_line <= n15 ? near : off_line >= n25 ? far : near + (far - near) * (off_line - n15) / (n25 - n15);
        // Mig 5088: the plan's defensive line — the whole block that much higher (Klopp) or deeper (a low block)
        // than its formation's generic plan.
        FH_BEHAVIOUR(block_plan_defensive_line);
        x += params_.plan_shift_m[v.team & 1];
        if (x < Fixed64::one()) x = Fixed64::one();
    }
    FH_BEHAVIOUR(block_step_up_deep_wide);
    {   // G5.219 (§8.325): their ball deep in their own third and by a touchline — a real block steps up on it (the spot
        // table is by the ball's depth alone): by role, metres higher (DFL benchmarks_tracking_deepwide.py THE OTHER
        // SIDE BY ROLE v ours). Full from 70 m off our line and 20.16 m off the centre line, faded in over the 5 m and
        // the 8 m before [FH]. Rows physics.block.wide_up_<role>; none = 0.
        const Fixed64 up = params_.wide_up[static_cast<int>(v.role)];
        const Fixed64 ay = math::fx_abs(world.ball().pos.y);
        const Fixed64 d0 = Fixed64::fromInt(65), y0 = Fixed64::fromFraction(1216, 100);
        if (up.raw != 0 && off_line > d0 && ay > y0) {
            Fixed64 fd = (off_line - d0) / Fixed64::fromInt(5), fy = (ay - y0) / Fixed64::fromInt(8);
            if (fd > Fixed64::one()) fd = Fixed64::one();
            if (fy > Fixed64::one()) fy = Fixed64::one();
            x += up * fd * fy;
        }
        // G5.221 (§8.327): and squeezes while it stays there — DFL by the spell's age (benchmarks_tracking_deepwide.py): the real
        // lines climb 0.5-1.4 m/s over the first ~7 s (CB 47.7 → 51.5 m off their line, ST 79.1 → 85.3). Rows; none = 0.
        FH_BEHAVIOUR(block_squeeze_deep_wide);
        const Fixed64 sq = params_.squeeze[static_cast<int>(v.role)];
        const std::uint64_t t0 = dw_since_[v.team & 1];
        if (sq.raw != 0 && t0 != 0 && world.tickCount() > t0) {
            Fixed64 age = Fixed64::fromInt(static_cast<std::int64_t>(world.tickCount() - t0)) * core::kTickDt;
            if (age > params_.squeeze_max_s) age = params_.squeeze_max_s;
            x += sq * age;
        }
    }
    Vec2 at{(x - hx) * v.sg, v.across_def};
    if (params_.gs_r.raw > 0) {   // G5.85 (§8.186): ball near our goal — between it and the goal
        FH_BEHAVIOUR(block_goal_side_of_ball);
        const Vec2 g{-v.sg * hx, Fixed64::zero()};
        const Fixed64 db = math::length(Vec2{v.ball_to.x - g.x, v.ball_to.y - g.y});
        if (db < params_.gs_r && math::length(Vec2{at.x - v.ball_to.x, at.y - v.ball_to.y}) < params_.gs_w) {
            Fixed64 t = db - params_.gs_m;
            if (t < Fixed64::one()) t = Fixed64::one();
            const Fixed64 dp = math::length(Vec2{at.x - g.x, at.y - g.y});
            if (dp > t) at = Vec2{g.x + (at.x - g.x) * t / dp, g.y + (at.y - g.y) * t / dp};
        }
    }
    return at;
}

}  // namespace fh::game::ai
