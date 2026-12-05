// game/src/ai/concepts/Recognize.cpp — see Recognize.hpp. Each block is one generated machine; its comment is
// the page's "when he enters it" arrows the rules follow. First cuts, [FH] numbers — sculpted over time.

#include "ai/concepts/Recognize.hpp"
#include "ai/Possession.hpp"

#include <algorithm>

#include <cmath>

namespace fh::game::ai::concepts {

namespace {
struct V { double x = 0, y = 0; };
V v2(const math::Vec3& p) { return {p.x.toDouble(), p.y.toDouble()}; }
double len(V a) { return std::sqrt(a.x * a.x + a.y * a.y); }
double dist(V a, V b) { return len({a.x - b.x, a.y - b.y}); }
bool ours(Phase p) { return p == Phase::InPossession || p == Phase::AttackingTransition || p == Phase::OurSetPiece; }
bool kick(core::Action a) { return a != core::Action::None; }
}  // namespace

void Recognizer::configurePerception(const core::ModelParams& mp, int slots) {
    Perception p;
    const auto pm = [&](const char* k, double d) { return mp.fixed(k, static_cast<std::int64_t>(d * 1000)).toDouble(); };
    p.reach_m = pm("physics.perception.reach_m", p.reach_m);
    p.near_m = pm("physics.perception.near_m", p.near_m);
    p.past_m = pm("physics.perception.past_m", p.past_m);
    p.numbers_m = pm("physics.perception.numbers_m", p.numbers_m);
    p.man_m = pm("physics.perception.man_m", p.man_m);
    p.space_m = pm("physics.perception.space_m", p.space_m);
    for (int s = 0; s < slots && s < 32; ++s) perc_[s] = p;
}

void Recognizer::set(core::SlotIndex s, int id, std::uint8_t state, std::int16_t other, std::uint64_t tick, std::uint64_t hold) {
    MachineState& m = st_[s & 31][static_cast<std::size_t>(id - gen::kFirst)];
    // A label that lasts one tick (a kick) is kept `hold` ticks so a person can read it.
    if (state == kAsleep && m.state != kAsleep && hold && tick < m.since + hold) return;
    if (state != m.state) m.since = tick;
    m.state = state;
    m.other = other;
}

void Recognizer::update(const core::World& w, const Brain& b, const std::vector<Orders>& orders, std::uint64_t tick) {
    const int n = std::min<int>(w.playerCount(), 32);
    if (!init_) { got_from_.fill(-1); passed_to_.fill(-1); init_ = true; }
    const auto& team = b.teamOfSlot();
    const double hx = w.pitchHalfX().toDouble(), hy = w.pitchHalfY().toDouble();
    const double box_d = w.pitch().penaltyAreaDepth().toDouble(), box_w = w.pitch().penaltyAreaHalfWidth().toDouble();   // Law 1
    const auto& ball = w.ball();
    const V bp = v2(ball.pos), bv = v2(ball.vel);
    const int owner = ball.owner ? static_cast<int>(*ball.owner) : -1;
    const bool live = w.restartTeam() == 0xFF && w.outStage() == 0;
    // memory: who got it, who passed to whom
    if (owner != owner_) {
        if (owner >= 0) {
            got_at_[owner] = tick;
            const int k = ball.last_kicker == 0xFF ? -1 : static_cast<int>(ball.last_kicker);
            got_from_[owner] = k >= 0 && k != owner && team[k] == team[owner] ? k : -1;
        }
        owner_ = owner;
    }
    for (int s = 0; s < n && s < static_cast<int>(orders.size()); ++s)
        if (kick(orders[s].action) && orders[s].pass_to != 0xFF) { passed_at_[s] = tick; passed_to_[s] = orders[s].pass_to; }

    // the man on the ball: how tight is the nearest opponent (the ball read, the carry)
    double press_on_owner = 99;
    int presser = -1;
    if (owner >= 0)
        for (int q = 0; q < n; ++q)
            if (!w.sentOff(static_cast<core::SlotIndex>(q)) && team[q] != team[owner]) { const double d = dist(v2(w.player(q).pos), v2(w.player(owner).pos)); if (d < press_on_owner) { press_on_owner = d; presser = q; } }

    // DEFENDING LAYERS (owner 11/28: "man on ball man is 1st then on either side is 2nd then 1 more removed is 3rd etc" ·
    // "yes add both": cover is goal-side, and it can come from behind):
    // for each side, its 1st = the man going to the ball (press / chase, nearest the ball), else its man nearest the ball.
    // Only men GOAL-SIDE of the 1st (level or nearer our goal, 2 m grace) can cover him; each is behind him (within 4 m
    // across — the centre-back covering his full-back) or on his left / right (facing up the pitch), and ranked out from
    // him on that side: the nearest = a 2nd (within 15 m, else a 3rd), the next = a 3rd, more = 4th+. A man nearer their
    // goal than the 1st covers nothing: 4th+ (or Recovering, if he's getting back). Read for both sides every tick.
    std::array<int, 32> layer{}, side{};   // layer 1 = 1st, 2 = 2nd, 3 = 3rd, 4 = 4th+; side +1 left / −1 right / 2 behind
    for (int tm = 0; tm < 2; ++tm) {
        int first = -1; double fd = 1e9;
        for (int pass = 0; pass < 2 && first < 0; ++pass)
            for (int q = 0; q < n; ++q) {
                if (w.sentOff(q)) continue;   // Law 12.4: he has left the field
                if (team[q] != tm || w.isKeeper(static_cast<core::SlotIndex>(q))) continue;
                const PlayerState* j = b.stateOf(static_cast<core::SlotIndex>(q));
                if (pass == 0 && j != DefendingBlock::pressBall() && j != DefendingBlock::chaseBall()) continue;
                const double d = dist(v2(w.player(q).pos), bp);
                if (d < fd) { fd = d; first = q; }
            }
        if (first < 0) continue;
        layer[first] = 1;
        const V f = v2(w.player(static_cast<core::SlotIndex>(first)).pos);
        const double sgt = w.attackSign(static_cast<std::uint8_t>(tm));
        for (int q = 0; q < n; ++q)
            if (!w.sentOff(static_cast<core::SlotIndex>(q)) && team[q] == tm && q != first && !w.isKeeper(static_cast<core::SlotIndex>(q))) layer[q] = 4;   // until ranked
        for (const int sd : {1, -1, 2}) {
            std::vector<std::pair<double, int>> on;
            for (int q = 0; q < n; ++q) {
                if (w.sentOff(q)) continue;   // Law 12.4: he has left the field
                if (team[q] != tm || q == first || w.isKeeper(static_cast<core::SlotIndex>(q))) continue;
                const V m = v2(w.player(q).pos);
                if ((m.x - f.x) * sgt > 2.0) continue;                         // nearer their goal than the 1st: no cover
                const int qs = std::fabs(m.y - f.y) < 4.0 && (f.x - m.x) * sgt > 2.0 ? 2 : (m.y - f.y) * sgt >= 0 ? 1 : -1;
                if (qs == sd) on.push_back({dist(m, f), q});
            }
            std::sort(on.begin(), on.end());
            for (std::size_t r = 0; r < on.size(); ++r) {
                layer[on[r].second] = r == 0 ? (on[r].first <= 15.0 ? 2 : 3) : r == 1 ? 3 : 4;
                side[on[r].second] = sd;
            }
        }
    }

    // [54] REALLY (mig 5122) — per team, from where everyone actually is: the pressure man = the nearest of us to the
    //      ball; the cover = on each side of him (facing up the pitch), the nearest goal-side mate within 15 m.
    std::array<int, 2> really_p{-1, -1};
    std::array<std::array<int, 2>, 2> really_c{{{-1, -1}, {-1, -1}}};
    for (int tm = 0; tm < 2; ++tm) {
        double best = 1e9;
        for (int q = 0; q < n; ++q) {
            if (w.sentOff(q)) continue;   // Law 12.4: he has left the field
            if (team[q] != tm || w.isKeeper(static_cast<core::SlotIndex>(q))) continue;
            const double d = dist(v2(w.player(static_cast<core::SlotIndex>(q)).pos), bp);
            if (d < best) { best = d; really_p[tm] = q; }
        }
        if (really_p[tm] < 0) continue;
        const double sgt = w.attackSign(static_cast<std::uint8_t>(tm));
        const V pm = v2(w.player(static_cast<core::SlotIndex>(really_p[tm])).pos);
        std::array<double, 2> cd{15.0, 15.0};
        for (int q = 0; q < n; ++q) {
            if (w.sentOff(q)) continue;   // Law 12.4: he has left the field
            if (team[q] != tm || q == really_p[tm] || w.isKeeper(static_cast<core::SlotIndex>(q))) continue;
            const V qm = v2(w.player(static_cast<core::SlotIndex>(q)).pos);
            if ((qm.x - pm.x) * sgt > 2.0) continue;                 // goal-side of the pressure man (2 m grace)
            const double d = dist(qm, pm);
            const int side = (qm.y - pm.y) * sgt >= 0 ? 0 : 1;        // 0 = his left, 1 = his right
            if (d <= cd[side]) { cd[side] = d; really_c[tm][side] = q; }
        }
    }
    for (int si = 0; si < n; ++si) {
        if (w.sentOff(si)) continue;   // Law 12.4: he has left the field
        const auto s = static_cast<core::SlotIndex>(si);
        const auto& pl = w.player(s);
        const int t = team[si];
        const double sg = w.attackSign(static_cast<std::uint8_t>(t));   // +1 attacks +x (Law 8.1: ends change)
        const V me = v2(pl.pos), vel = v2(pl.vel);
        const double fwd = vel.x * sg;                        // toward their goal
        const double depth = (me.x - bp.x) * sg;              // + = nearer their goal than the ball
        const Phase ph = b.phaseOfPlayer(s);
        const bool keeper = w.isKeeper(s);
        const Role role = b.roleOf(s);
        const Orders& o = si < static_cast<int>(orders.size()) ? orders[si] : Orders{};
        const bool our_ball = ours(ph);
        const bool mine = owner == si;
        const double ball_third = bp.x * sg;                  // + = their half

        // [17] BALL READ — open: nobody of theirs within 3 m of the man on the ball and he faces forward;
        //      closed: one is, or he faces his own goal. Everyone reads it, both sides.
        if (owner >= 0) {
            const auto& op = w.player(static_cast<core::SlotIndex>(owner));
            const double osg = w.attackSign(static_cast<std::uint8_t>(team[owner]));
            const bool facing_own = op.face.x.toDouble() * osg < 0;
            set(s, gen::BallRead, press_on_owner <= 3.0 || facing_own ? gen::ball_read::Closed : gen::ball_read::Open,
                static_cast<std::int16_t>(owner), tick);
        } else set(s, gen::BallRead, kAsleep, -1, tick);

        // [36] OFF THE BALL — the engine's off-ball decision this tick, one to one.
        {
            std::uint8_t st = kAsleep;
            switch (o.why) {
                case Why::Hold: st = gen::off_ball::Hold; break;
                case Why::Press: st = gen::off_ball::Press; break;
                case Why::Chase: st = gen::off_ball::Chase; break;
                case Why::MeetPass: st = gen::off_ball::MeetPass; break;
                case Why::Mark: st = gen::off_ball::Mark; break;
                case Why::AttackBox: st = gen::off_ball::AttackBox; break;
                case Why::RunLine: st = gen::off_ball::RunLine; break;
                case Why::LawDistance: st = gen::off_ball::LawDistance; break;
                default: break;
            }
            set(s, gen::OffBall, st, o.other, tick);
        }
        // [37] STRIKING THE BALL — the kick his body does (core::Action), held 0.5 s to be read.
        {
            std::uint8_t st = kAsleep;
            switch (o.action) {
                case core::Action::ShortPass: st = gen::ball_action::ShortPass; break;
                case core::Action::GroundKick: st = gen::ball_action::GroundKick; break;
                case core::Action::LoftedKick: st = gen::ball_action::LoftedKick; break;
                case core::Action::Shot: st = gen::ball_action::Shot; break;
                case core::Action::Tackle: st = gen::ball_action::Tackle; break;
                case core::Action::Dive: st = gen::ball_action::Dive; break;
                default: break;
            }
            set(s, gen::BallAction, st, o.pass_to == 0xFF ? -1 : o.pass_to, tick, 15);
        }
        // [18] OUR BALL, HOW WE MOVE IT — build-up in our third, circulating beyond it, switching when the ball
        //      flies across, progressing when a pass goes forward 15 m+.
        {
            std::uint8_t st = kAsleep;
            if (ph == Phase::InPossession) {
                if (std::fabs(bv.y) > 12 && owner < 0) st = gen::ip_team::Switch;
                else if (bv.x * sg > 10 && owner < 0) st = gen::ip_team::Progress;
                else if (ball_third < -hx / 3) st = gen::ip_team::BuildUp;
                else st = gen::ip_team::Circulate;
            }
            set(s, gen::IpTeam, st, -1, tick, 20);
        }
        // [19] OUR BALL, WHERE HE STANDS — build-up shape in our third, front shape in theirs, else width and depth.
        set(s, gen::IpShape, ph != Phase::InPossession || keeper ? kAsleep
                             : ball_third < -hx / 3 ? gen::ip_shape::BuildShape
                             : ball_third > hx / 3 ? gen::ip_shape::MidShape : gen::ip_shape::WidthDepth, -1, tick);
        // [20] REST DEFENCE — our ball: a centre-back / holder 15 m+ behind it stays back; a full-back ahead of it is
        //      released; the back men moving up behind the attack step up.
        {
            std::uint8_t st = kAsleep;
            if (our_ball && !keeper && ph != Phase::OurSetPiece) {
                if (role == Role::FB && depth > 0) st = gen::rest_defence::GoesForward;
                else if ((role == Role::CB || role == Role::DM || role == Role::FB) && depth < -15)
                    st = fwd >= 2 ? gen::rest_defence::StepsUp : gen::rest_defence::StaysBack;
            }
            set(s, gen::RestDefence, st, -1, tick);
        }
        // [21] SUPPORT — a mate has it: third man (he passed in the last 2 s and keeps going), showing short (moving
        //      to it inside 20 m), offering behind (running toward their line ahead of it), offering width (out
        //      wide, level or ahead), moving across (sideways to the ball side).
        {
            std::uint8_t st = kAsleep;
            if (owner >= 0 && !mine && team[owner] == t && !keeper) {
                const V op = v2(w.player(static_cast<core::SlotIndex>(owner)).pos);
                const V to{op.x - me.x, op.y - me.y};
                const double d = len(to), toward = d > 0 ? (vel.x * to.x + vel.y * to.y) / d : 0;
                if (passed_at_[si] && tick < passed_at_[si] + 60 && fwd >= 2) st = gen::support::ThirdMan;
                else if (d <= 20 && toward >= 1.5) st = gen::support::ShowShort;
                else if (depth > 0 && fwd >= 2.5) st = gen::support::OfferBehind;
                else if (std::fabs(me.y) >= hy - 12 && depth > -5) st = gen::support::OfferWide;
                else if ((me.y < op.y ? vel.y : -vel.y) >= 1.5) st = gen::support::MoveAcross;
            }
            set(s, gen::Support, st, -1, tick);
        }
        // [22] RECEIVING — meeting it (the pass is to him and he goes to it); just got it facing forward = opening up;
        //      played it straight back to who gave it = set back.
        {
            std::uint8_t st = kAsleep;
            if (o.why == Why::MeetPass || (ball.pass_to == si && owner < 0)) st = gen::receive::Meeting;
            else if (mine && tick < got_at_[si] + 12 && pl.face.x.toDouble() * sg > 0.5) st = gen::receive::OpeningUp;
            if (kick(o.action) && tick < got_at_[si] + 15 && o.pass_to != 0xFF && o.pass_to == got_from_[si]) st = gen::receive::SetBack;
            set(s, gen::Receive, st, -1, tick, 15);
        }
        // [23] RUNS — the engine's run onto their line = in behind.
        set(s, gen::Run, o.why == Why::RunLine ? gen::run::InBehind : kAsleep, -1, tick);
        // [24] ATTACKING THE BOX — the engine's attack-the-box run = attacking a zone.
        set(s, gen::BoxAttack, o.why == Why::AttackBox ? gen::box_attack::Zone : kAsleep, -1, tick);
        // [25] CARRYING — on the ball: shielding (one of theirs within 1.5 m, slow), taking him on (within 3 m, going
        //      at him), driving (forward 3 m/s+); a pass with one of theirs within 3 m = commit, then release.
        {
            std::uint8_t st = kAsleep;
            if (mine && presser >= 0) {
                const V pp = v2(w.player(static_cast<core::SlotIndex>(presser)).pos);
                const V to{pp.x - me.x, pp.y - me.y};
                const double sp = len(vel), toward = press_on_owner > 0 ? (vel.x * to.x + vel.y * to.y) / press_on_owner : 0;
                if (press_on_owner <= 1.5 && sp < 2) st = gen::carry::Protect;
                else if (press_on_owner <= 3 && toward > 1) st = gen::carry::BeatMan;
                else if (fwd >= 3) st = gen::carry::Drive;
            }
            if (kick(o.action) && o.why == Why::Pass && owner == si && press_on_owner <= 3) st = gen::carry::CommitRelease;
            set(s, gen::Carry, st, -1, tick, 20);
        }
        // [26] PASSING — a return to the man who gave it him = combination; in behind / into space = through a line.
        {
            std::uint8_t st = kAsleep;
            if (kick(o.action) && (o.why == Why::Pass || o.why == Why::InBehind || o.why == Why::IntoSpace)) {
                if (o.pass_to != 0xFF && o.pass_to == got_from_[si] && tick < got_at_[si] + 90) st = gen::pass::Combination;
                else if (o.why != Why::Pass) st = gen::pass::ThroughLines;
            }
            set(s, gen::Pass, st, o.pass_to == 0xFF ? -1 : o.pass_to, tick, 30);
        }
        // [27] SHOOTING — from 18 m+ = from distance, else placing it.
        {
            std::uint8_t st = kAsleep;
            if (kick(o.action) && o.why == Why::Shoot) st = dist(me, {sg * hx, 0}) > 18 ? gen::shot::Distance : gen::shot::Place;
            set(s, gen::Shot, st, -1, tick, 30);
        }
        // [28] CROSSING — within 6 m of their goal line = cut-back, else early.
        {
            std::uint8_t st = kAsleep;
            if (kick(o.action) && o.why == Why::Cross) st = hx - me.x * sg < 6 ? gen::cross::CutBack : gen::cross::Early;
            set(s, gen::Cross, st, -1, tick, 30);
        }
        // [29] BACK LINE — their ball, a centre-back or full-back: stepping up (1 m/s+ toward their goal), dropping
        //      (1 m/s+ toward ours), else holding.
        set(s, gen::BackLine, (!our_ball && !keeper && (role == Role::CB || role == Role::FB))
                ? (fwd >= 1 ? gen::back_line::StepUp : fwd <= -1 ? gen::back_line::Drop : gen::back_line::Hold) : kAsleep, -1, tick);
        // [30] BLOCK — their ball, settled: sliding to the ball side (1.5 m/s+ sideways toward it) = shift, else at
        //      our line of engagement.
        {
            std::uint8_t st = kAsleep;
            if (ph == Phase::DefendingBlock && !keeper) st = ((me.y < bp.y ? vel.y : -vel.y) >= 1.5) ? gen::block::Shift : gen::block::Height;
            set(s, gen::Block, st, -1, tick);
        }
        // [31] PRESS TRIGGER — their ball, settled: the presser = go; everyone else waiting.
        set(s, gen::PressTrigger, ph == Phase::DefendingBlock && !keeper
                ? (o.why == Why::Press ? gen::press_trigger::Go : gen::press_trigger::Waiting) : kAsleep, -1, tick);
        // [32] INTERCEPT — a loose ball last kicked by them, and he goes for it = jumping the loose pass.
        set(s, gen::Intercept, owner < 0 && live && o.why == Why::Chase && ball.last_kicker != 0xFF && team[ball.last_kicker] != t
                ? gen::intercept::JumpLoose : kAsleep, -1, tick);
        // [33] BOX DEFENCE — their ball wide in our third: the nearest to the carrier closes the crosser; the others
        //      inside our box guard it.
        {
            std::uint8_t st = kAsleep;
            if (!our_ball && owner >= 0 && team[owner] != t && !keeper && bp.x * sg < -(hx - 35) && std::fabs(bp.y) > 18) {
                if (presser == si) st = gen::box_defence::Crosser;
                else if (me.x * sg < -(hx - box_d) && std::fabs(me.y) < box_w) st = gen::box_defence::Crosses;
            }
            set(s, gen::BoxDefence, st, -1, tick);
        }
        // [Formation] his side's formation (one state per catalogue family) and, when it has versions, which version —
        //      from the board layout the side plays (gen::kFormations, generated from the catalogue). The engine plays one
        //      per side today; Structure / Game plan will choose between several.
        {
            std::uint8_t fam = kAsleep;
            int vm = 0; std::uint8_t vs = kAsleep;
            for (const auto& r : gen::kFormations)
                if (board_[t & 1] == r.board) { fam = r.family; vm = r.version_machine; vs = r.version; break; }
            set(s, gen::Formation, fam, -1, tick);
            for (int id = gen::kFirst; id <= gen::kLast; ++id)
                for (const auto& r : gen::kFormations)
                    if (r.version_machine == id) { set(s, id, id == vm ? vs : kAsleep, -1, tick); break; }
        }
        // [38] ROLE — what he is in the play, from what HE is doing (owner 11/28: each player decides; two can both be the
        //      1st defender — a feature). Their ball: the presser / loose-ball man = 1st; the second man in the trap or the
        //      cover behind the presser = 2nd; ahead of the ball and getting back = recovering; anyone else = 3rd.
        //      Our ball: on it = 1st attacker; a mate has it and he is within 20 m = 2nd; further = 3rd. The keeper = keeper.
        {
            std::uint8_t st = kAsleep;
            const PlayerState* job = b.stateOf(s);
            if (keeper) st = gen::role::Keeper;
            else if (our_ball) {
                if (mine) st = gen::role::FirstAttacker;
                else {
                    const V ref = owner >= 0 && team[owner] == t ? v2(w.player(static_cast<core::SlotIndex>(owner)).pos) : bp;
                    st = dist(me, ref) <= 20 ? gen::role::SecondAttacker : gen::role::ThirdAttacker;
                }
            } else {
                // layers out from the ball (above); a man ahead of the ball and getting back is Recovering whatever his ring
                if (job == DefendingBlock::pressBall() || job == DefendingBlock::chaseBall() || layer[si] == 1) st = gen::role::FirstDefender;
                else if (depth > 2 && (fwd <= -1 || b.machineOf(s, MachineId::Recover).state != kAsleep)) st = gen::role::Recovering;
                else if (layer[si] == 2) st = gen::role::SecondDefender;
                else if (layer[si] == 3) st = gen::role::ThirdDefender;
                else st = gen::role::FurtherDefender;
            }
            set(s, gen::Role, st, -1, tick);
            // [47] OFFSIDE LINE: WHERE IS HE? — our ball, a man not on it: metres he is onside of their line (their second-last
            //      man, halfway, or the ball — Possession::offsideLine). Clear > 3 m; within it level = on the shoulder, or
            //      timing the run if he's running onto the line; past it he knows he's off — getting back if he's coming
            //      back (1 m/s toward our goal), else staying out of it. The only way onside is back toward our goal.
            {
                std::uint8_t off = kAsleep;
                if (our_ball && !keeper && !mine && live) {
                    const double line = Possession::offsideLine(static_cast<std::uint8_t>(t), w, team).toDouble();
                    const double gap = line - me.x * sg;
                    const bool running = o.why == Why::RunLine || o.why == Why::InBehind;
                    if (gap > 3.0) off = gen::offside_read::Clear;
                    else if (gap >= -0.3) off = running ? gen::offside_read::Timing : gen::offside_read::Shoulder;
                    else off = fwd < -1.0 ? gen::offside_read::Back : gen::offside_read::Out;
                }
                set(s, gen::OffsideRead, off, -1, tick);
            }
            // [46] WHICH SIDE OF THE 1st? — a 2nd / 3rd / 4th+ defender on his left or right (facing up the pitch), or behind him
            const bool layered = st == gen::role::SecondDefender || st == gen::role::ThirdDefender || st == gen::role::FurtherDefender;
            set(s, gen::CoverSide, layered && side[si] ? (side[si] == 2 ? gen::cover_side::Behind : side[si] > 0 ? gen::cover_side::Left : gen::cover_side::Right) : kAsleep, -1, tick);
            // [48]–[53] WHAT HE SEES — a defender's situation as HE perceives it (docs/game-brains.md §5.2; mig 5120). Awake
            //      while his own possession read says they have the ball (settled or just won it), ball live, not the keeper.
            //      Every distance is his perception profile's (perc_): what "mine", "near", "tight", "a lot" mean to him.
            {
                const Perception& P = perc_[si & 31];
                const bool see = !keeper && live && (ph == Phase::DefendingBlock || ph == Phase::DefensiveTransition);
                std::uint8_t sb = kAsleep, sf = kAsleep, sz = kAsleep, sn = kAsleep, sm = kAsleep, sp = kAsleep;
                std::int16_t sb_other = -1, sm_other = -1;
                if (see) {
                    // [48] where is it, from me: past me first (the ball nearer our goal than him), then nearest of us AND
                    //      within his reach = mine; a mate nearer (or beyond his reach) and within his "near" = near; else far
                    const double d_me = dist(me, bp);
                    int nearest = -1; double nd = 1e9;
                    for (int q = 0; q < n; ++q) {
                        if (w.sentOff(q)) continue;   // Law 12.4: he has left the field
                        if (team[q] != t || w.isKeeper(static_cast<core::SlotIndex>(q))) continue;
                        const double d = dist(v2(w.player(static_cast<core::SlotIndex>(q)).pos), bp);
                        if (d < nd) { nd = d; nearest = q; }
                    }
                    if (depth > P.past_m) sb = gen::sees_ball::Past;
                    else if (nearest == si && d_me <= P.reach_m) sb = gen::sees_ball::Nearest;
                    else if (d_me <= P.near_m) { sb = gen::sees_ball::Near; if (nearest != si) sb_other = static_cast<std::int16_t>(nearest); }
                    else sb = gen::sees_ball::Far;
                    // [49] the carrier's body: toward our goal / across / toward his own goal (none when the ball is loose)
                    if (owner >= 0 && team[owner] != t) {
                        const auto& op = w.player(static_cast<core::SlotIndex>(owner));
                        const double osg = w.attackSign(static_cast<std::uint8_t>(team[owner]));   // +1: he attacks +x (toward our goal)
                        const double fl = len(V{op.face.x.toDouble(), op.face.y.toDouble()});
                        const double fx = fl > 1e-6 ? op.face.x.toDouble() * osg / fl : 0;
                        sf = fx > 0.5 ? gen::sees_facing::OurGoal : fx < -0.5 ? gen::sees_facing::OwnGoal : gen::sees_facing::Across;
                    }
                    // [50] where on the pitch: thirds from our goal (35 m), wide = outside the width of the penalty box
                    {
                        const double from_ours = bp.x * sg + hx;
                        const bool wide = std::fabs(bp.y) > box_w;
                        if (from_ours < 35) sz = wide ? gen::sees_zone::OurThirdWide : gen::sees_zone::OurThirdCentral;
                        else if (from_ours < 70) sz = wide ? gen::sees_zone::MiddleWide : gen::sees_zone::MiddleCentral;
                        else sz = wide ? gen::sees_zone::TheirThirdWide : gen::sees_zone::TheirThirdCentral;
                    }
                    // [51] numbers round the ball: our outfield men v theirs within what he takes in
                    {
                        int us = 0, them = 0;
                        for (int q = 0; q < n; ++q) {
                            if (w.sentOff(q)) continue;   // Law 12.4: he has left the field
                            if (w.isKeeper(static_cast<core::SlotIndex>(q))) continue;
                            if (dist(v2(w.player(static_cast<core::SlotIndex>(q)).pos), bp) > P.numbers_m) continue;
                            (team[q] == t ? us : them)++;
                        }
                        sn = us > them ? gen::sees_numbers::Up : us < them ? gen::sees_numbers::Down : gen::sees_numbers::Even;
                    }
                    // [52] my man: his direct opponent tight (within what he calls tight) or away; none = the spare man
                    {
                        const int dop = b.directOpponent(s);
                        if (dop < 0) sm = gen::sees_man::None;
                        else {
                            sm_other = static_cast<std::int16_t>(dop);
                            sm = dist(me, v2(w.player(static_cast<core::SlotIndex>(dop)).pos)) <= P.man_m ? gen::sees_man::Tight : gen::sees_man::Away;
                        }
                    }
                    // [53] space behind us: our deepest outfield man to our goal line, against what he calls a lot
                    {
                        double deepest = 1e9;
                        for (int q = 0; q < n; ++q)
                            if (!w.sentOff(static_cast<core::SlotIndex>(q)) && team[q] == t && !w.isKeeper(static_cast<core::SlotIndex>(q)))
                                deepest = std::min(deepest, v2(w.player(static_cast<core::SlotIndex>(q)).pos).x * sg + hx);
                        sp = deepest > P.space_m ? gen::sees_space::Lots : gen::sees_space::Little;
                    }
                }
                set(s, gen::SeesBall, sb, sb_other, tick);
                set(s, gen::SeesFacing, sf, sf != kAsleep ? static_cast<std::int16_t>(owner) : -1, tick);
                set(s, gen::SeesZone, sz, -1, tick);
                set(s, gen::SeesNumbers, sn, -1, tick);
                set(s, gen::SeesMan, sm, sm_other, tick);
                set(s, gen::SeesSpace, sp, -1, tick);
            }
            // [54] REALLY — what the situation calls for for him (truth, not his read): their ball (truly theirs, or he
            //      reads it as theirs), live, not the keeper. Ball past him (2 m) = Recovery, else pressure / cover / balance.
            {
                std::uint8_t rl = kAsleep;
                std::int16_t rl_other = -1;
                const bool theirs_true = owner >= 0 && team[owner] != t;
                const bool see_theirs = ph == Phase::DefendingBlock || ph == Phase::DefensiveTransition;
                if (!keeper && live && (theirs_true || see_theirs)) {
                    if (depth > 2.0) rl = gen::really::Recovery;
                    else if (really_p[t] == si) rl = gen::really::Pressure;
                    else if (really_c[t][0] == si || really_c[t][1] == si) { rl = gen::really::Cover; rl_other = static_cast<std::int16_t>(really_p[t]); }
                    else rl = gen::really::Balance;
                }
                set(s, gen::Really, rl, rl_other, tick);
            }
        }
        // [34] / [35] SET PIECES — by the restart: corners (in the box = target / the ring; else short / the edge),
        //      free kicks (ours = the routine; theirs within 12 m of the ball = the wall), throw-ins.
        {
            std::uint8_t so = kAsleep, sth = kAsleep;
            const std::uint8_t rt = w.restartTeam();
            if (rt != 0xFF && !keeper) {
                const auto k = w.restartKind();
                const V spot = v2(w.restartSpot());
                const bool in_box_att = me.x * sg > hx - box_d && std::fabs(me.y) < box_w;
                const bool in_box_def = me.x * sg < -(hx - box_d) && std::fabs(me.y) < box_w;
                if (rt == t) {
                    if (k == core::MatchEventType::Corner) so = in_box_att ? gen::set_ours::CornerTarget : gen::set_ours::Short;
                    else if (k == core::MatchEventType::FreeKick) so = gen::set_ours::FreeKick;
                    else if (k == core::MatchEventType::ThrowIn) so = gen::set_ours::Throw;
                } else {
                    if (k == core::MatchEventType::Corner) sth = in_box_def ? gen::set_theirs::Ring : gen::set_theirs::Edge;
                    else if (k == core::MatchEventType::FreeKick && dist(me, spot) < 12) sth = gen::set_theirs::Wall;
                    else if (k == core::MatchEventType::ThrowIn) sth = gen::set_theirs::Throw;
                }
            }
            set(s, gen::SetOurs, so, -1, tick);
            set(s, gen::SetTheirs, sth, -1, tick);
        }
    }
}

}  // namespace fh::game::ai::concepts
