// game/src/ai/Possession.hpp
//
// G5.22 (DESIGN §8.120): in possession, rebuilt clean on the player state
// machines (Players.hpp). The old possession code — the pass ladder, keep-it,
// support-spot calculator, give-and-go, blind-side runs, overlaps, rest
// defence, unmarking, the call system, the look-age model, lapses — is gone.
// What a pro side does with the ball comes from real data and is grown only
// where a measured gap asks.
//
//   OnBall   the carrier. Time on the ball is the World's (the StatsBomb hold
//            curves, physics.tempo.*, G5.4 / G5.18): he asks for his best
//            action every tick and carries meanwhile; the World releases it.
//            Best action, in order: a shot (the real policy: one roll a spell
//            against the share of releases at his spot that are shots, by distance
//            × goal angle, StatsBomb); a pass by the real pass policy (each mate
//            weighted by the share of real passes from this zone to his zone,
//            shared among the mates there; only ones the race read says we win;
//            one roll a spell; lofted / crossed at the real shares) — each
//            pass for a man short of their line split into to-feet and IN
//            BEHIND by the real share for his gap (DFL, G5.27): the ball into
//            the space a real roll past the line, on the ground weighted to
//            arrive as his run does, else in the air; a clearance (our end,
//            nothing safe); else keep carrying. Whatever he has chosen, until
//            the World lets it go he carries the ball — at goal, off the nearest
//            man (G5.29) — and the kick goes at its aim, not the way he runs.
//   Receive  ... a ball in behind for him: he runs on to its spot while it is
//            behind him and will get there, and keeps his run while it is loose.
//   Support  his role's real spot for this ball (below), kept onside.
//   Receive  the pass is his: get in line with it (G5.5), else the race spot.
//   Keeper   set on the ball-goal line, depth with the ball's distance;
//            dives at a shot he can't run to.
//
// The support spot is real data, as the block's: by role and the ball's
// distance from THEIR line in 10 m bands, the mean metres off their line a pro
// side in possession stands — DFL tracking (benchmarks_tracking_possession.py
// POSSESSION SHAPE; Bundesliga, not a PL figure). Across: slideY.

#pragma once

#include "ai/Players.hpp"
#include "core/ModelParams.hpp"

namespace fh::game::ai {

struct PossessionParams {
    math::Fixed64 spot[kRoleCount][kBandCount]{};   // metres off THEIR line
    math::Fixed64 width[kRoleCount][kBandCount]{};  // G5.102: formation width factor by the ball's band (permille)
    // G5.120 (§8.221): the side on the ball by the ball's |y| in 4 m bins (0-4 … 24-28, 28+): each role's slide
    // toward the ball's side (m, between bin centres 2, 6 … 26, 30), and a lone DM / AM / ST's side a spell —
    // the share of frames on the ball's side and his m toward it on the ball's side / the far side.
    static constexpr int kYBins = 8;
    bool slide_on = true, lone_on = true;
    math::Fixed64 slide[kRoleCount][kYBins]{};
    math::Fixed64 lone_p[kRoleCount][kYBins]{}, lone_near[kRoleCount][kYBins]{}, lone_far[kRoleCount][kYBins]{};
    bool slide_ramp = false;   // §8.238: the slide ramped to 0 inside 2 m of the centre line (continuous across it)
    math::Fixed64 slideAt(int role, math::Fixed64 ball_y) const;   // signed: toward the ball's side
    // The shot policy (G5.23): of the balls let go at a spot, the share that are
    // shots — by distance (<12, 12-18, 18-25, 25-35 m) × goal angle (<0.25,
    // 0.25-0.5, 0.5+ rad). StatsBomb PL 2015/16 open play
    // (benchmarks_statsbomb_shots.py SHOT POLICY); none past 35 m.
    math::Fixed64 shot_p[4][3]{};
    // G5.198 (§8.304): shot_p x this by the goal-side crowd (0-1 / 2-3 / 4-5 / 6+ outfielders nearer the goal centre) —
    // StatsBomb 360 P(shot) in the cell over its (distance, angle) share (benchmarks_statsbomb_360_shotpolicy.py). crowd off = 1.
    bool shot_crowd = false;
    math::Fixed64 shot_crowd_k[4][3][4]{};
    // The pass policy (G5.25): from each origin zone (their line 0-18 / 18-35 /
    // 35-52 / 52-70 / 70+ m × centre |y| < 20.16 or wide), the share of real
    // passes ending in each zone, and the share lofted / crossed — StatsBomb PL
    // 2015/16 open play (benchmarks_statsbomb_passes.py PASS POLICY).
    math::Fixed64 pass_to[10][10]{}, pass_loft[10]{}, pass_cross[10]{};
    // G5.59 (§8.160): the share is over every pass, but the chooser only picks among
    // zones holding a mate; × this when the zone is held (DFL recipient zones at the
    // kick, iterative fit — benchmarks_tracking_passzone.py kKappa). 1 = off.
    math::Fixed64 pass_kappa[10][10]{};
    math::Fixed64 pass_far[10][5]{}, pass_far_lift[2]{}; bool pass_wing_on = true;   // lift [centre / wide origin];   // G5.172 (§8.278): of a wide end zone's share, the far wing's [origin][end depth band]
    // G5.73 (§8.174): the share of real passes played high (StatsBomb height High), by the
    // passer's metres off his own goal 0-35 / 35-70 / 70+ and the pass's length at the band
    // middles 5 … 55 m — benchmarks_statsbomb_highpass.py --length. A pass to feet goes high at
    // this share, the race read deciding only its risk. 0 in [0][0] = off (the old pass_loft roll).
    math::Fixed64 pass_high[3][6]{};
    bool high_on = true;
    math::Fixed64 mark_lift[3][5]{};  // G5.83 (§8.184): x his nearest opponent 0-2 / 2-3.5 / 3.5-5 / 5-8 / 8+ m, by his m off our goal 0-35 / 35-70 / 70+
    bool mark_on = false;
    math::Fixed64 mark_lift_hi[3][5]{};   // G5.157 (§8.262): the high pass's marker lift (DFL Height high)
    bool mark_hi_on = false;
    math::Fixed64 pick_lambda[3]{};   // G5.74 (§8.175): a zone's share split among its mates ~ e^(-d/lambda), by the passer's m off our goal 0-35 / 35-70 / 70+ (0 = even)
    bool wing_near_full = false;       // G5.248 (§8.354): a wide zone's far-wing share is held back only when a mate stands on the far wing
    math::Fixed64 len_lift[6]{};       // §8.236: a mate's weight by the pass's length 0-10/10-20/20-30/30-40/40-50/50+ m (1 = off) [FH fit to StatsBomb PL 15/16 open-play lengths]
    math::Fixed64 pace_lift[4]{};      // §8.237: a mate's weight by his speed <1 / 1-2 / 2-4 / 4+ m/s (1 = off) [FH fit to DFL PICK BY PACE]
    // G5.76 (§8.177): the share of passes to our own keeper by the passer's 10 m off our goal
    // (StatsBomb PL 15/16); he is out of the zone split. physics.pass.gk_on 0 = in the split as before.
    math::Fixed64 gk_share[10]{};
    bool gk_on = true;
    math::Fixed64 high_risk{};   // a high pass the race read says they win, at this share (physics.pass.high_risk_weight)
    math::Fixed64 high_risk_mid{};   // 12/03: the same from midfield (35 m+ off both lines; physics.pass.high_risk_mid, 0 = high_risk)
    // G5.75 (§8.176): the same by the pass's direction too — forward (within 60° of straight at
    // their goal) / lateral / back — [origin][dir][band], benchmarks_statsbomb_highpass.py --dir.
    // Off (physics.pass.high_dir_on 0) = pass_high. dir < 0 = pass_high.
    math::Fixed64 pass_high_dir[3][3][6]{};
    bool high_dir_on = true;
    math::Fixed64 highShare(math::Fixed64 own_m, math::Fixed64 len, int dir = -1) const;
    // G5.235 (§8.341): the pass's direction band for highShare, from its metres toward their goal and its length —
    // five angle bands off straight at goal (0-30 / 30-45 / 45-60 / 60-120 / 120+ deg) when physics.pass.high5_on,
    // else G5.75's three cones (within 60 deg / lateral / back).
    int highDir(math::Fixed64 fwd, math::Fixed64 len) const;
    math::Fixed64 pass_high5[3][5][6]{}; bool high5_on = false;
    math::Fixed64 risk_weight{};
    math::Fixed64 behind_risk{};
    bool behind_split = false;   // G5.161 (§8.266): each mode of a ball in behind at its real share, the read only its risk
    // G5.91 (§8.192): the ball in behind goes to a man already running at their goal — the real lift by
    // his speed toward their goal at the kick (<0 / 0-2 / 2-4 / 4-6 / 6+ m/s), among the attackers -1..18 m
    // short of their line (DFL benchmarks_tracking_behind.py BEHIND PICK). behind.lift_on 0 = off.
    math::Fixed64 behind_lift[5]{math::Fixed64::one(), math::Fixed64::one(), math::Fixed64::one(), math::Fixed64::one(), math::Fixed64::one()};   // ×1 until configure() (tests)
    bool behind_lift_on = true;
    // 12/01 (physics.cross.land_<d>_<s>, permille): where a cross into space comes down — StatsBomb PL 15/16 open-play high
    // crosses ending in the box, by depth off the line (0-3 / 3-6 / 6-9 / 9-12 / 12-15 / 15-18 yd) x side (near post side /
    // between the posts / far side). All zero (no rows) = the one spot cross_depth_m out, between the posts, as before.
    math::Fixed64 cross_land[6][3]{}; bool cross_land_on = false;
    bool space_on = true; math::Fixed64 space_wide_y{}, cross_depth_m{}, space_max_s{}, space_risk{}, space_roll_m{}; int space_margin_ticks = 0;   // G5.54: the ball into an empty zone ahead   // a ball in behind the race read says they win, at this share (G5.51)   // an unsafe pass's weight, × its zone share
    math::Fixed64 space_back_m = math::Fixed64::fromInt(2);   // physics.space.back_m (G5.58)
    math::Fixed64 clear_from_m{};                   // our end: within this of our line
    // G5.139 (§8.243): clear the danger — the share of foot releases that are clearances by where he is
    // (own box / own third outside it / midfield / their third) and his nearest outfield opponent
    // (under 1.2 / 1.2-3 / 3-6 / 6+ m), StatsBomb 360 (benchmarks_statsbomb_clear.py rates, §8.106);
    // rolled once a spell like the shot (on by default; clear_on 0 = off). Struck 24 m+ off the middle: up his touchline.
    bool clear_on = false;
    // G5.144 (§8.248): the keeper's long ball at the real share (StatsBomb PL 15/16): goal kicks / open play
    // go 40 m+ at long_goal_kick / long_open, to a mate long_min_m-long_max_m off him, else long_m upfield.
    bool gk_long_on = false;
    math::Fixed64 gk_long_kick{}, gk_long_open{}, gk_long_min_m{}, gk_long_max_m{}, gk_long_m{};
    // G5.145 (§8.249): a pass under 20 m x this by the passer's band off their line (0-18 ... 70+) and its direction
    // (forward / lateral / back, 45 deg cones); 1 = off. Fitted to StatsBomb SHORT PASSES.
    math::Fixed64 short_dir[5][3]{};
    // G5.214 (§8.320): a 30 m+ high pass from our own third x this by the kicker's spot across (centre / half / wide) and the
    // lane its aim is in on his side (his wing / his channel / centre / far channel / far wing); 1 = off. Fitted to StatsBomb LONG PASS ACROSS.
    math::Fixed64 long_lane[3][5]{};
    math::Fixed64 long_beyond{};   // G5.212 (§8.318): a 30 m+ high ball from our own third lands beyond the man by the real offsets x this (0 = to the man)
    math::Fixed64 reach_max{math::Fixed64::fromInt(50)};   // G5.210: the longest pass he aims, m (no row = 50; capped by his kick range)
    math::Fixed64 diag_lo{math::Fixed64::fromInt(35)}, diag_hi{math::Fixed64::fromInt(70)};   // G5.210: the §8.284 pass diag's band, m off their line (diag only)
    math::Fixed64 risk_own3{};   // G5.202 (§8.308): risk_weight for passes from our own third (0 = risk_weight)
    // R3 (11/30): each passer's own risk — his technique rating scales how often he still plays a pass the read says
    // they win (tq.slot<s>.risk_ground / risk_high, ×1000, written by GameServer from game_technique_effects; none = ×1)
    math::Fixed64 tq_risk_ground[32]{}, tq_risk_high[32]{}, tq_read_reach[32]{};
    math::Fixed64 read_reach{};   // physics.pass.read_reach_m: the reach the pass read grants their men (1 m = before)
    bool tq_risk_on = false;
    math::Fixed64 space_lead_s{};   // G5.195 (§8.301): aim the ball into space ahead of a runner, his spot this far on; 0 = the zone's middle
    bool space_contest = false;   // G5.194 (§8.300): a ball into space theirs reach first stays in at space_risk (else dropped)
    math::Fixed64 space_high{};   // G5.230 (§8.336): the ball into an empty zone goes high at the real share for its length; the high one is played whoever is first
    bool edge_own = false;   // G5.193 (§8.299): the edge also turns him back off his own goal line
    math::Fixed64 edge_m{};   // G5.141 (§8.245): any carry line turns back in within this of the touchline / their goal line (3 m); 0 = off
    math::Fixed64 clear_rate[4][4]{}, clear_touch_y{}, clear_len_q[5]{};
    // G5.188 (§8.294): a foot clearance goes out at the real share by his spot (0-6 / 6-18 / 18-35 / 35+ m off our line x
    // inside / wide the box's width): behind for a corner, over his touchline for a throw-in (StatsBomb PL 15/16,
    // benchmarks_statsbomb_clearcorner.py, foot only); the rest upfield as before. clear_out off = G5.139's aim.
    bool clear_out = false;
    math::Fixed64 clear_out_corner[4][2]{}, clear_out_throw[4][2]{};   // clear_len_q: the aim's metres upfield at 0/25/50/75/100% of a draw
    // G5.81 (§8.182): pressed (a man inside 3 m), his carry's line to that man — toward / across / the
    // rest away — DFL controlled first touches (benchmarks_tracking_firsttouch.py PRESSED TOUCH).
    bool press_on = true; math::Fixed64 press_toward{}, press_across{};
    static constexpr int kLineZones = 10; int line_w[kLineZones][12]{}, line_pw[kLineZones][12]{}; math::Fixed64 line_press_m = math::Fixed64::fromInt(5);   // permille by zone x sector (configure())
    bool line_on = true;   // G5.128 (§8.229): a free carry's line drawn from the real free carries by zone
    bool line_latch = true;   // G5.132 (§8.233): the carry line's zone + pressure latched for the spell
    math::Fixed64 pass_min_m{};
    math::Fixed64 onside_margin_m{};
    math::Fixed64 spread_r_m{}, spread_k{}, spread_max_m{};   // G5.118 (§8.219): a supporting man's spot steps off a mate within spread_r_m (0 = off); DFL SPACING fit: 12 m, 0.8
    math::Fixed64 keeper_depth_m{}, keeper_depth_k{}, keeper_depth_max_m{}, keeper_long_m{};
    // G5.122 (§8.223): their ball within 25 m of our goal centre, his metres off the line by its distance
    // (<12 / 12-18 / 18-25) x our outfielders goal-side of it (0-1 / 2-3 / 4+) — StatsBomb PL 15/16 freeze
    // frames at the strike, medians (benchmarks_statsbomb_finish.py). keeper_gs_on false = the old formula.
    bool keeper_gs_on = true; math::Fixed64 keeper_gs_depth[3][3]{};
    // 12/02 (physics.keeper.cross_depth_m): their man on the ball wide inside 35 m of our line — the keeper stands this far off
    // his line (real 2.2 m, DFL). 0 = off (the depth formula / gs table as before).
    math::Fixed64 keeper_cross_depth_m{};
    // 12/01 (physics.keeper.claim): their ball (not a strike) he can take inside his box, no later than their first man
    // + claim_margin ticks — he comes for it (the chase), whatever the block's "their pass, nobody chases" says. 0 = off.
    bool keeper_claim = false; int keeper_claim_margin = 0;
    // 12/01 (physics.keeper.claim_set): his chase for a ball in the air eases off over his stopping run (sets under it). 0 = off.
    bool keeper_claim_set = false;
    // Runs into the box (G5.26), by the ball's zone (their line 0-18 / 18-35 /
    // 35-52 × centre or wide): the share of time with 0 / 1 / 2 / 3+ of ours in
    // the box zone (0-18 m, |y| < 20.16), the mean count by role, where they stand
    // (metres off the line, |y|) — DFL tracking (benchmarks_tracking_box.py).
    math::Fixed64 box_k[6][4]{}, box_role[6][kRoleCount]{}, box_depth[6]{}, box_ay[6]{};
    // G5.53 (§8.154): how many, by their line inside box_line_deep_m (16) or not — [zone][deep][0..3+], DFL.
    math::Fixed64 box_kl[6][2][4]{}, box_line_deep_m{}, box_line_deep_out_m{};   // G5.61: deep until back past out_m
    bool box_spot_near = true;   // G5.60: the box spots go to the runners nearest them (physics.box.spot_near)
    bool box_from_pass = true;   // G5.60: the zone our pass is going to (physics.box.from_pass)
    math::Fixed64 line_usual[14]{}, follow_line_m{};
    // G5.89 (§8.190): the striker / AM drifts into their wide channel on the ball's side. By the
    // ball's zone [35-52 centre, 35-52 wide, 52-70 wide] x [ST, AM] x [ahead 18-35 wide, level 35-52
    // wide]: the real share of his frames there (DFL benchmarks_tracking_zonemates.py), and where
    // (m off their line, |y|). One roll a man a spell a zone. drift_on 0 = off.
    math::Fixed64 drift_p[3][2][2]{}, drift_tl[3][2][2]{}, drift_y[3][2][2]{};
    // G5.216 (§8.322): the ball within 35 m of our line and wide — the striker's roll to that wing (0 = off), his spot there
    math::Fixed64 drift_deep_p{}, drift_deep_tl{math::Fixed64::fromFraction(575, 10)}, drift_deep_y{math::Fixed64::fromFraction(242, 10)};
    // G5.125 (§8.226): the ball wide 18-35 / 35-52 m off their line — a DM/CM, AM, WIDE or ST on its side goes to
    // support the man on it (DFL benchmarks_tracking_wingmates.py: real sides have 0.84-0.88 mates in the ball's own
    // wide zone, ours 0.43-0.65). [zone 18-35 / 35-52][role]: the roll a man a spell (FH fit to the real role
    // counts), and the spot from the ball, m ahead (toward their line) / in (toward the centre line). wing_on 0 = off.
    math::Fixed64 wing_p[2][kRoleCount]{}, wing_ah[2][kRoleCount]{}, wing_in[2][kRoleCount]{};
    bool wing_on = true;
    // G5.168 (§8.274): a FB / DM-CM / WIDE of the side on the ball holds his touchline — real ones stand within 5 m of
    // it at a kick FB 23/42/51% (ball 0-35 / 35-70 / 70+ m off their line, his side the ball's), far side 2/24/28;
    // WIDE 17/21/19, far 2/6/8; DM-CM 5/8/9, far 0/4/9 (DFL benchmarks_tracking_widerecv.py); ours 0-14%: one
    // mean-fitted width each. [zone][near/far][role]: the share against one roll a man a spell; rolled, his spot is touch_m_max x
    // u^1.5 off the line (real within-5 m: a quarter inside 0.6 m, ~60% inside 2.2 m). touch_on 0 = off.
    math::Fixed64 touch_p[3][3][2][kRoleCount]{}, touch_m_max{};   // [ball band][spell age 0-3/3-8/8+ s (G5.170)][near/far][role]
    math::Fixed64 touch_fb_ahead[2][3][3]{};   // G5.174 (§8.280): a FB on his touchline, m ahead of the ball [near/far][ball band][spell age]
    bool touch_fb_depth = true, touch_fb_run = true;
    bool touch_on = true, touch_latch = true;   // G5.171: once on his line, he keeps it the spell
    bool drift_on = true;   // G5.62: their line's mean depth by the ball (5 m bins); support men follow a deeper one
    bool box_restart_keep = true;   // G5.61: our restart (or the call to come after their touch): runners held, no redraw (physics.box.restart_keep)
    bool box_stay = true;   // G5.61: a box runner in the box stays one when a redraw rolls fewer (physics.box.stay)
    bool box_spell_roll = true;   // G5.61: one roll a spell for how many run (box and channel), each zone reads it (physics.box.spell_roll)
    bool box_sticky = true;   // G5.60 (§8.161): a redraw keeps the men already running (physics.box.sticky)
    // G5.56 (§8.157): their wide channel on the ball's side — [zone][deep] mean men, by role, depth, |y| (DFL).
    math::Fixed64 chan_n[6][2]{}, chan_role[6][kRoleCount]{}, chan_depth[6]{}, chan_ay[6]{};
    // Balls in behind (G5.27): by the man's gap short of their line (2 m bins,
    // 0-18 m), the real share of passes for him that are played in behind him (met
    // past the line as it stood at the kick); where it is met past the line (p25-p75
    // roll); the share in the air — DFL tracking (benchmarks_tracking_behind.py).
    math::Fixed64 behind_gap[9]{}, behind_past_lo{}, behind_past_hi{}, behind_air{}, behind_lead_s{};
    // Runs onto their line (G5.45): a man of ours 0-12 m short of it, the ball not
    // going forward, starts a run at his role's real rate a second; he runs to a
    // gap short of the (live) line rolled from his role's real p25 / median / p75
    // of where such runs get to — DFL tracking (benchmarks_tracking_runs.py).
    math::Fixed64 run_rate[kRoleCount]{}, run_end[kRoleCount][3]{}, run_min_m{}, run_max_s{}, run_ball_fwd{};
    // His depth for the possession (G5.46): a real man's gap to their line is ~80%
    // a matter of which possession it is — he takes his own depth for the spell,
    // sd 4-9 m by role, little shared with his mates (corr 0.25), little to do with
    // the ball's side or the man. His spell offset from his role's spot, rolled once
    // a possession through the real p10 / p25 / p50 / p75 / p90 (+ = further from
    // their line) — DFL tracking (benchmarks_tracking_gapspread.py SPELL OFFSET).
    math::Fixed64 depth_q[kRoleCount][5]{};
    // The front man on their line (G5.47): a real side's most advanced outfielder
    // stands p10 / p25 / p50 / p75 / p90 -0.7 / 0.5 / 1.6 / 3.0 / 4.8 m short of
    // their offside line with the ball 10-60 m out (flat by band; past it 15-29% of
    // frames) and holds the job a median 2.2 s — DFL tracking
    // (benchmarks_tracking_shoulder.py, front man's gap). Ours rolls his gap through
    // it once a tenure, never nearer than onside_margin_m (no pass avoids a man
    // past the line yet); a mate takes the job only front_swap_m further on.
    // The second man (G5.49): 1.2 / 2.5 / 4.2 / 6.7 / 9.9 m short (p10 … p90, ball
    // 10-60 m out, DFL), never nearer than the front man's gap.
    math::Fixed64 front_q[5]{}, front_swap_m{}, second_q[5]{};
    bool front_keep_busy = true;   // G5.63: a busy holder (the pass's man, a runner) keeps the front job
    // [behaviour: poss_front_close_cap]
    // G5.50: how fast a line job closes on his spot on top of the line's velocity
    // [FH, fitted to the real ball-still runs, 41.7 a team-match, DFL]; 0 = uncapped.
    math::Fixed64 front_close{};
    void configure(const core::ModelParams& p);
};

class Possession {
public:
    Possession() { params_.configure(core::ModelParams{}); }   // the real tables, no DB needed
    void configure(const core::ModelParams& p) { params_.configure(p); }
    const PossessionParams& params() const { return params_; }
    math::Vec2 spot(const PlayerView& v, const core::World& world, const std::vector<std::uint8_t>& team_of_slot) const;

    static const ActingState* onBall();
    static const ActingState* support();
    static const ActingState* receive();
    static const ActingState* keeper();
    static const ActingState* attackBox();
    static const ActingState* runLine();

    // Once a tick per team (Brain::think): who runs into the box — how many from
    // the real shares for the ball's zone, who by the real role counts (nearest
    // first among equals); re-drawn when the ball changes zone or every 3 s.
    void assignRunners(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                       const std::vector<Role>& role_of_slot, std::uint64_t match_seed);
    // Once a tick per team (Brain::think, after assignRunners): who starts a run
    // onto their line (G5.45), and whose run is over.
    void assignRuns(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                    const std::vector<Role>& role_of_slot, std::uint64_t match_seed);
    // Once a tick per team (after assignRuns): who is the front man (G5.47).
    void assignFront(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot);
    std::uint8_t front(std::uint8_t team, int k = 0) const { return front_[team & 1][k & 1]; }
    std::uint64_t frontSince(std::uint8_t team, int k = 0) const { return front_at_[team & 1][k & 1]; }
    bool onLine(std::uint8_t team, std::uint8_t slot) const { return front_[team & 1][0] == slot || front_[team & 1][1] == slot; }
    // The front / second man's gap short of their line for this tenure (G5.47 / G5.49), metres.
    math::Fixed64 frontGap(const PlayerView& v) const;
    bool running(std::uint8_t slot) const { return slot < 32 && run_[slot].on; }
    math::Fixed64 runEndGap(std::uint8_t slot) const { return slot < 32 ? run_[slot].end_gap : math::Fixed64{}; }
    math::Fixed64 runY(std::uint8_t slot) const { return slot < 32 ? run_[slot].y : math::Fixed64{}; }
    // Their offside line in `team`'s attack direction (Law 11): their second-last
    // man, else halfway; never behind the ball. Metres along +sg.
    static math::Fixed64 offsideLine(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot);
    // How fast that line moves, world x m/s (G5.47): the velocity of whoever sets it
    // (their second-last man, or the ball past him); 0 at halfway.
    static math::Fixed64 offsideLineVelX(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot);
    bool runner(std::uint8_t slot) const { return slot < 32 && ((runners_ >> slot) & 1u); }
    bool channel(std::uint8_t slot) const { return slot < 32 && ((chan_ >> slot) & 1u); }   // G5.56: his runner spot is their wide channel
    int runnerIndex(std::uint8_t slot) const;   // 0, 1, 2 … among his team's runners (their box spots)
    int ballZone(std::uint8_t team) const { return zone_[team & 1]; }
    void reset() { runners_ = 0; chan_ = 0; zone_[0] = zone_[1] = -1; drawn_[0] = drawn_[1] = 0; deep_[0] = deep_[1] = false; won_[0] = won_[1] = 0; had_[0] = had_[1] = false; for (auto& f : front_) f[0] = f[1] = 0xFF; for (auto& f : front_at_) f[0] = f[1] = 0; for (auto& l : led_) l = Led{}; for (auto& r : run_) r = Run{}; for (auto& l : latch_) l = LineLatch{}; for (auto& t : touch_latch_) t = 0; }
    // The tick this team's live spell on the ball began (a restart or a loss ends one).
    std::uint64_t spellStart(std::uint8_t team) const { return won_[team & 1]; }
    // §8.284 diag (harness only, never read by the sim): our passes with the ball 35-70 m off their line — each to-feet
    // candidate's weight by length band 0-10 … 50+ m before the race read (pre) and as offered (post, raw >> 8), how many the read
    // cut, and the band chosen.
    struct PassDiag { std::int64_t pre[6] = {}, post[6] = {}; long n[6] = {}, cut[6] = {}, chosen[6] = {}, other = 0, dec = 0;
                      std::int64_t zpre[10] = {}, zpost[10] = {}, zreal[10] = {}; long zhas[10] = {}, zch[10] = {};
                      // §8.354 by origin x destination zone (the diag band's decisions): decisions by origin; a mate there; the table's share
                      // (x kappa where a mate is); the weight after the wing split and pick, after the lifts, before the read, after it; chosen
                      long od_dec[10] = {}, od_has[10][10] = {}, od_ch[10][10] = {}; std::int64_t od_tab[10][10] = {}, od_tk[10][10] = {}, od_s1[10][10] = {}, od_s2[10][10] = {}, od_s3[10][10] = {}, od_s4[10][10] = {};
                      long sp_try[10] = {}, sp_far[10] = {}, sp_late[10] = {}, sp_theirs[10] = {}, sp_add[10] = {}; };   // §8.300 ball into space gates by zone   // §8.300 by destination zone
    const PassDiag& passDiag() const { return pdiag_; }
    PassDiag& passDiagMut() const { return pdiag_; }   // the on-ball state writes it (diag only)
    std::uint8_t spotBranch(std::uint8_t slot) const { return slot < 32 ? spot_branch_[slot] : 0; }   // §8.238 diag: 0 base / 1 drift / 2 wing / 3 lone / 8 touchline (§8.277) (harness only)
    // G5.132 (§8.233): the carry line's zone and pressure, latched at his spell's first carryDir call so
    // the drawn line holds for the spell (it read a new zone row / table as he crossed a zone or a man
    // crossed 3-4 m: his move swung 45+ deg about once a second and he never got going).
    struct LineLatch { std::uint64_t at = ~std::uint64_t{0}; int z = 0; bool pr = false, cone = false; };
    LineLatch& lineLatch(std::uint8_t slot) const { return latch_[slot & 31]; }
    // His depth offset for this spell (G5.46), metres further from their line.
    math::Fixed64 spellDepth(const PlayerView& v) const;

    // A ball in behind as the passer meant it (G5.27): for whom, the spot it is
    // played to, the tick he asked for it. The man it is for runs to the spot
    // (Receive), not to the earliest point of its line.
    struct Led { std::uint8_t to = 0xFF; math::Vec2 at{}; std::uint64_t tick = 0; };
    void noteLed(std::uint8_t passer, std::uint8_t to, const math::Vec2& at, std::uint64_t tick) {
        if (passer < 32) led_[passer] = Led{to, at, tick};
    }
    const Led& led(std::uint8_t passer) const { static const Led none{}; return passer < 32 ? led_[passer] : none; }

private:
    PossessionParams params_{};
    std::uint32_t runners_ = 0;
    std::uint8_t spot_k_[32]{};   // G5.60: his box spot (0 ball side, 1 far side, 2 middle, 3+ deeper) from the draw
    std::uint32_t chan_ = 0;   // G5.56: those of runners_ whose spot is the wide channel
    void assignChannel(std::uint8_t team, const core::World& world, const std::vector<std::uint8_t>& team_of_slot,
                       const std::vector<Role>& role_of_slot, std::uint64_t match_seed, int z, bool deep, std::uint32_t keep = 0);
    int zone_[2] = {-1, -1};
    std::uint64_t drawn_[2] = {0, 0};
    bool deep_[2] = {false, false};   // G5.53: their line was inside box_line_deep_m at the last draw
    std::uint64_t won_[2] = {0, 0};
    mutable std::uint64_t touch_latch_[32] = {};   // G5.171 (§8.277): the spell (won_ + 1) he went to his touchline in; 0 = none
    mutable std::uint8_t spot_branch_[32] = {};
    mutable PassDiag pdiag_{};   // §8.284 diag   // §8.238 diag, never read by the sim
    mutable LineLatch latch_[32];
    bool had_[2] = {false, false};
    std::uint8_t front_[2][2] = {{0xFF, 0xFF}, {0xFF, 0xFF}};   // [team][front man, second man]
    std::uint64_t front_at_[2][2] = {{0, 0}, {0, 0}};
    math::Fixed64 rollGap(const math::Fixed64* q, std::uint64_t at, const PlayerView& v, int salt) const;
    Led led_[32]{};
    struct Run { bool on = false; std::uint64_t until = 0; math::Fixed64 end_gap{}, y{}; };
    Run run_[32]{};
};

}  // namespace fh::game::ai
