// game/tests/test_laws.cpp
//
// The Laws of the Game as the engine holds them (migs 5370 / 5374 / 5375 / 5378 / 5380):
// Law 1 core::Pitch, Law 2 core::MatchBall, Law 3.1 core::TeamSize, Law 7
// core::MatchDuration and the World's clock (7.4), Law 8.1 the kick-off signal and the change of ends. With no DB
// rows each falls back to the Law's own numbers; with rows it takes them.

#include "test_harness.hpp"
#include "core/MatchBall.hpp"
#include "core/MatchDuration.hpp"
#include "core/Pitch.hpp"
#include "core/TeamSize.hpp"
#include "core/World.hpp"

using namespace fh::game::core;
using fh::game::math::Fixed64;
using fh::game::math::Vec2;
using fh::game::math::Vec3;

FH_TEST(law1_pitch_areas_run_from_the_posts) {
    const Pitch p;
    FH_EXPECT_EQ(p.halfX().raw, Fixed64::fromFraction(105, 2).raw);
    FH_EXPECT_EQ(p.halfY().raw, Fixed64::fromInt(34).raw);
    FH_EXPECT_EQ(p.goalHalfWidth().raw, Fixed64::fromFraction(366, 100).raw);
    // 3.66 + 16.5 and 3.66 + 5.5: the areas' half-widths, as the old constants had them
    FH_EXPECT_EQ(p.penaltyAreaHalfWidth().raw, Fixed64::fromFraction(2016, 100).raw);
    FH_EXPECT_EQ(p.goalAreaHalfWidth().raw, Fixed64::fromFraction(916, 100).raw);
    FH_EXPECT(p.inPenaltyArea(Fixed64::fromInt(40), Fixed64::fromInt(20), 1));        // 12.5 m off, 20 m across
    FH_EXPECT(!p.inPenaltyArea(Fixed64::fromInt(35), Fixed64::zero(), 1));            // 17.5 m off
    FH_EXPECT(!p.inPenaltyArea(Fixed64::fromInt(40), Fixed64::fromInt(21), 1));       // wide of it
    FH_EXPECT(p.inPenaltyArea(-Fixed64::fromInt(40), Fixed64::zero(), -1));           // the other end
}

FH_TEST(law1_pitch_takes_its_rows) {
    ModelParams m;
    m.setMilli("law.1.field_length_m", 100000);
    m.setMilli("law.1.penalty_area_m", 16000);
    const Pitch p{m};
    FH_EXPECT_EQ(p.halfX().raw, Fixed64::fromInt(50).raw);
    FH_EXPECT_EQ(p.penaltyAreaHalfWidth().raw, (Fixed64::fromFraction(366, 100) + Fixed64::fromInt(16)).raw);
    const Pitch small = p.resized(Fixed64::fromInt(30), Fixed64::fromInt(20));
    FH_EXPECT_EQ(small.halfX().raw, Fixed64::fromInt(30).raw);
    FH_EXPECT_EQ(small.penaltyAreaDepth().raw, Fixed64::fromInt(16).raw);   // markings keep, size changes
}

FH_TEST(law2_ball_radius_is_half_its_diameter) {
    const MatchBall b;
    FH_EXPECT_EQ(b.radius().raw, Fixed64::fromFraction(109, 1000).raw);   // the old kBallRadius, bit for bit
    FH_EXPECT_EQ(b.mass().raw, Fixed64::fromFraction(424, 1000).raw);
    ModelParams m;
    m.setMilli("law.2.diameter_m", 220);
    FH_EXPECT_EQ(MatchBall{m}.radius().raw, Fixed64::fromFraction(11, 100).raw);
}

FH_TEST(law3_team_size) {
    const TeamSize t;
    FH_EXPECT(t.check(11, 1).empty());
    FH_EXPECT(t.check(7, 1).empty());
    FH_EXPECT(!t.check(12, 1).empty());   // more than eleven
    FH_EXPECT(!t.check(6, 1).empty());    // fewer than seven: no match
    FH_EXPECT(!t.check(11, 0).empty());   // no goalkeeper
    FH_EXPECT(!t.check(11, 2).empty());   // two goalkeepers
}

FH_TEST(law7_halves_of_45_minutes) {
    const MatchDuration d;
    FH_EXPECT_EQ(d.halfMinutes(), 45);
    FH_EXPECT_EQ(d.halfLengthTicks(), 45u * 60u * static_cast<std::uint32_t>(kTickRate));
    ModelParams m;
    m.setMilli("law.7.half_minutes", 40000);   // halves agreed shorter (7.1)
    FH_EXPECT_EQ(MatchDuration{m}.halfLengthTicks(), 40u * 60u * static_cast<std::uint32_t>(kTickRate));
}

// Law 7.4: a penalty awarded as the half's time runs out — the half waits until it is completed.
FH_TEST(law7_penalty_extends_the_half) {
    const std::uint32_t half = 30;   // one second halves; no stoppages, nothing added
    World w{2, Fixed64::fromInt(7), Fixed64::fromFraction(105, 2), Fixed64::fromInt(34), half};
    w.setTeam(0, 0); w.placePlayer(0, Vec3{-Fixed64::fromInt(40), Fixed64::fromInt(30), Fixed64::zero()}, Vec2{Fixed64::one(), Fixed64::zero()});
    w.setTeam(1, 1); w.placePlayer(1, Vec3{-Fixed64::fromInt(45), -Fixed64::fromInt(30), Fixed64::zero()}, Vec2{Fixed64::one(), Fixed64::zero()});
    w.giveBall(0);
    for (int t = 0; t < 10; ++t) w.tick();
    w.setDeadBall(MatchEventType::Penalty, 0, Vec3{Fixed64::fromFraction(83, 2), Fixed64::zero(), Fixed64::zero()});
    for (int t = 0; t < 3 * static_cast<int>(half); ++t) w.tick();
    FH_EXPECT_EQ(w.period(), 1);   // time is up, the penalty is not taken: still the first half
    FH_EXPECT(w.penaltyPending());
    w.giveBall(1);                 // completed (here: played by someone)
    w.tick();
    FH_EXPECT_EQ(w.period(), 2);   // then half-time at once
}

// Law 8.1: no kick-off before the referee's signal — an opponent inside 9.15 m, or a man in the wrong half, holds it.
FH_TEST(law8_kickoff_waits_for_the_signal) {
    World w{3, Fixed64::fromInt(7), Fixed64::fromFraction(105, 2), Fixed64::fromInt(34), 0};   // a fresh World: home's kick-off
    const Vec2 e{Fixed64::one(), Fixed64::zero()};
    w.setTeam(0, 0); w.placePlayer(0, Vec3{-Fixed64::fromFraction(3, 10), Fixed64::zero(), Fixed64::zero()}, e);   // the taker at the ball
    w.setTeam(1, 1); w.placePlayer(1, Vec3{Fixed64::fromInt(5), Fixed64::zero(), Fixed64::zero()}, e);               // 5 m off: inside the circle
    w.setTeam(2, 0); w.placePlayer(2, Vec3{-Fixed64::fromInt(20), Fixed64::fromInt(10), Fixed64::zero()}, e);
    FH_EXPECT(!w.kickoffSet(0));
    w.tick();
    FH_EXPECT(!w.ball().owner.has_value());   // no signal: the taker may not touch it
    w.placePlayer(1, Vec3{Fixed64::fromInt(10), Fixed64::zero(), Fixed64::zero()}, e);
    w.placePlayer(2, Vec3{Fixed64::fromInt(2), Fixed64::fromInt(10), Fixed64::zero()}, e);   // his own man over the halfway line
    FH_EXPECT(!w.kickoffSet(0));
    w.placePlayer(2, Vec3{Fixed64::zero(), Fixed64::fromInt(10), Fixed64::zero()}, e);       // on the line counts as his own half
    FH_EXPECT(w.kickoffSet(0));
    w.tick();
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT_EQ(*w.ball().owner, 0);
}

// Law 8.1 (mig 5381): at half-time the teams change ends — the attack signs flip, every man comes back out at the
// other end where he stood (turned about the centre mark), and the next match starts with home attacking +x again.
FH_TEST(law8_teams_change_ends_at_half_time) {
    const std::uint32_t half = 30;
    World w{2, Fixed64::fromInt(7), Fixed64::fromFraction(105, 2), Fixed64::fromInt(34), half};
    const Vec2 e{Fixed64::one(), Fixed64::zero()};
    w.setTeam(0, 0); w.placePlayer(0, Vec3{-Fixed64::fromInt(20), Fixed64::fromInt(10), Fixed64::zero()}, e);
    w.setTeam(1, 1); w.placePlayer(1, Vec3{Fixed64::fromInt(30), -Fixed64::fromInt(5), Fixed64::zero()}, -e);
    w.giveBall(0);
    FH_EXPECT_EQ(w.attackSign(0), 1);
    FH_EXPECT_EQ(w.attackSign(1), -1);
    FH_EXPECT_EQ(w.defenderOfEnd(1), 1);
    FH_EXPECT_EQ(w.ownGoalX(0).raw, (-Fixed64::fromFraction(105, 2)).raw);
    while (w.period() == 1) w.tick();
    FH_EXPECT_EQ(w.attackSign(0), -1);
    FH_EXPECT_EQ(w.attackSign(1), 1);
    FH_EXPECT_EQ(w.defenderOfEnd(1), 0);
    FH_EXPECT_EQ(w.attackerOfEnd(1), 1);
    FH_EXPECT_EQ(w.ownGoalX(0).raw, Fixed64::fromFraction(105, 2).raw);
    FH_EXPECT(w.player(0).pos.x.raw > 0);   // home now in the +x half, its own
    FH_EXPECT(w.player(1).pos.x.raw < 0);
    FH_EXPECT(w.player(0).face.x.raw < 0);  // facing the goal it attacks
    while (w.period() == 2) w.tick();       // full time: the next match
    FH_EXPECT_EQ(w.attackSign(0), 1);
}

FH_TEST(law8_ends_kept_when_asked) {   // the measuring harness (GAME_CHANGE_ENDS unset)
    World w{2, Fixed64::fromInt(7), Fixed64::fromFraction(105, 2), Fixed64::fromInt(34), 30};
    w.setChangeEnds(false);
    w.giveBall(0);
    while (w.period() == 1) w.tick();
    FH_EXPECT_EQ(w.attackSign(0), 1);
}

// Law 10.1 + Law 1 (mig 5382): a goal only with the WHOLE ball between the posts and under the bar; the frame — round
// 12 cm posts and bar on the goal line — sends the ball back.
namespace {
World shotAt(Fixed64 y, Fixed64 z) {   // a 25 m/s ball 2.5 m out from the +x goal, flying straight at the line
    World w{2, Fixed64::fromInt(7), Fixed64::fromFraction(105, 2), Fixed64::fromInt(34), 0};
    const Vec2 e{Fixed64::one(), Fixed64::zero()};
    w.setTeam(0, 0); w.placePlayer(0, Vec3{-Fixed64::fromInt(30), Fixed64::zero(), Fixed64::zero()}, e);
    w.setTeam(1, 1); w.placePlayer(1, Vec3{-Fixed64::fromInt(30), Fixed64::fromInt(20), Fixed64::zero()}, -e);
    w.giveBall(0);
    BallState b; b.pos = Vec3{Fixed64::fromInt(50), y, z}; b.vel = Vec3{Fixed64::fromInt(25), Fixed64::zero(), Fixed64::zero()};
    b.kick_alive = 60; b.last_kicker = 0;
    w.placeBall(b);
    return w;
}
int playOut(World& w) {   // ticks until it is a goal (1), comes back off the frame (-1), or neither in a second (0)
    for (int k = 0; k < 30; ++k) {
        w.tick();
        if (w.score(0) == 1) return 1;
        if (w.woodworkHits() > 0) return -1;
    }
    return 0;
}
}

FH_TEST(law10_goal_needs_the_whole_ball) {
    const World w = shotAt(Fixed64::zero(), Fixed64::one());
    const Fixed64 gw = Fixed64::fromFraction(366, 100);
    FH_EXPECT(w.wholeBallInGoal(Fixed64::zero(), Fixed64::zero()));
    FH_EXPECT(w.wholeBallInGoal(gw - Fixed64::fromFraction(11, 100), Fixed64::zero()));    // edge 1 mm inside the post
    FH_EXPECT(!w.wholeBallInGoal(gw - Fixed64::fromFraction(5, 100), Fixed64::zero()));    // half the ball across its line
    FH_EXPECT(!w.wholeBallInGoal(Fixed64::zero(), Fixed64::fromFraction(230, 100)));       // its top above the bar
    FH_EXPECT(w.wholeBallInGoal(Fixed64::zero(), Fixed64::fromFraction(222, 100)));        // just under it
}

FH_TEST(law10_ball_through_the_middle_is_a_goal) {
    World w = shotAt(Fixed64::zero(), Fixed64::one());
    FH_EXPECT_EQ(playOut(w), 1);
}

FH_TEST(law10_ball_comes_off_the_post) {
    World w = shotAt(Fixed64::fromFraction(372, 100), Fixed64::fromFraction(1, 2));   // square on the post (its axis 3.72)
    FH_EXPECT_EQ(playOut(w), -1);
    FH_EXPECT(w.ball().vel.x.raw < 0);    // straight back into the field
    FH_EXPECT(w.ball().vel.x > -Fixed64::fromInt(25) * Fixed64::fromFraction(80, 100));   // slower: restitution 0.79
    FH_EXPECT_EQ(w.score(0), 0);
}

FH_TEST(law10_in_off_the_inside_of_the_post) {   // its edge over the post's inner face: a glance, then in
    World w = shotAt(Fixed64::fromFraction(360, 100), Fixed64::fromFraction(1, 2));
    for (int k = 0; k < 30 && w.score(0) == 0; ++k) w.tick();
    FH_EXPECT(w.woodworkHits() > 0);
    FH_EXPECT_EQ(w.score(0), 1);
}

FH_TEST(law10_ball_comes_off_the_bar) {
    World w = shotAt(Fixed64::zero(), Fixed64::fromFraction(240, 100));   // its top above the bar's lower edge
    FH_EXPECT_EQ(playOut(w), -1);
    FH_EXPECT(w.ball().vel.x.raw < 0);
    FH_EXPECT_EQ(w.score(0), 0);
}

FH_TEST(law10_ball_inside_the_post_goes_in) {
    World w = shotAt(Fixed64::fromFraction(350, 100), Fixed64::fromFraction(1, 2));   // its edge 5 cm inside the post
    FH_EXPECT_EQ(playOut(w), 1);
}

FH_TEST_MAIN()

// ---- Law 12.1 / 12.4 (mig 5384): cautions and sending-offs ---------------------------------------------------------
// Every challenge a foul, no advantage, and the card shares as given: careless (none), reckless (a caution) or with
// excessive force (sent off). Team 0 is slots 0..n-1 (keeper 0), team 1 n..2n-1 (keeper n, by its goal at +x).
static World foulWorld(int per_side, int caution_milli, int red_milli) {
    World w{static_cast<std::size_t>(2 * per_side), Fixed64::fromInt(7), Fixed64::fromFraction(105, 2), Fixed64::fromInt(34), 0};
    for (int s = 0; s < 2 * per_side; ++s) {
        const int t = s < per_side ? 0 : 1, k = s % per_side;
        w.setTeam(static_cast<SlotIndex>(s), static_cast<std::uint8_t>(t));
        w.setKeeper(static_cast<SlotIndex>(s), k == 0);
        const Fixed64 x = t == 0 ? (k == 0 ? -Fixed64::fromInt(50) : -Fixed64::fromInt(5 + 3 * k))
                                 : (k == 0 ? Fixed64::fromInt(50) : Fixed64::fromInt(5 + 3 * k));
        w.placePlayer(static_cast<SlotIndex>(s), Vec3{x, Fixed64::fromInt(-20 + 4 * k), Fixed64::zero()}, Vec2{Fixed64::one(), Fixed64::zero()});
    }
    ModelParams m;
    for (const char* k : {"physics.foul.p_own_third", "physics.foul.p_middle_third", "physics.foul.p_their_third", "physics.foul.p_own_area"})
        m.setMilli(k, 1000);
    m.setMilli("physics.foul.advantage", 0);
    m.setMilli("physics.foul.p_caution", caution_milli);
    m.setMilli("physics.foul.p_sending_off", red_milli);
    w.configureFouls(m);
    return w;
}

// The tackler (team 1) dives in on the carrier (team 0) on the halfway line; the events of that tick.
static std::vector<MatchEvent> foulBy(World& w, SlotIndex carrier, SlotIndex tackler) {
    for (int k = 0; k < 2 * kTackleMissRecovery; ++k) w.tick();   // up off the turf from the last one
    w.placePlayer(carrier, Vec3{Fixed64::zero(), Fixed64::zero(), Fixed64::zero()}, Vec2{Fixed64::one(), Fixed64::zero()});
    w.placePlayer(tackler, Vec3{Fixed64::one(), Fixed64::zero(), Fixed64::zero()}, Vec2{-Fixed64::one(), Fixed64::zero()});
    w.giveBall(carrier);
    w.setAction(tackler, Action::Tackle);
    return w.tick();
}

static bool has(const std::vector<MatchEvent>& ev, MatchEventType t) {
    for (const auto& e : ev) if (e.type == t) return true;
    return false;
}

FH_TEST(law12_careless_foul_is_the_free_kick_alone) {
    World w = foulWorld(11, 0, 0);
    const auto ev = foulBy(w, 5, 16);
    FH_EXPECT(has(ev, MatchEventType::FreeKick));
    FH_EXPECT(!has(ev, MatchEventType::Caution));
    FH_EXPECT_EQ(w.cautions(16), 0);
    FH_EXPECT_EQ(w.yellowCards(1), 0u);
}

FH_TEST(law12_reckless_foul_is_a_caution) {
    World w = foulWorld(11, 1000, 0);
    const auto ev = foulBy(w, 5, 16);
    FH_EXPECT(has(ev, MatchEventType::Caution));
    FH_EXPECT(has(ev, MatchEventType::FreeKick));
    FH_EXPECT_EQ(w.cautions(16), 1);
    FH_EXPECT(!w.sentOff(16));
    FH_EXPECT_EQ(w.yellowCards(1), 1u);
}

FH_TEST(law12_second_caution_sends_him_off) {
    World w = foulWorld(11, 1000, 0);
    foulBy(w, 5, 16);
    const auto ev = foulBy(w, 5, 16);
    FH_EXPECT(has(ev, MatchEventType::SendingOff));
    FH_EXPECT(w.sentOff(16));
    FH_EXPECT_EQ(w.secondYellows(1), 1u);
    FH_EXPECT_EQ(w.redCards(1), 0u);              // straight reds only
    FH_EXPECT_EQ(w.onField(1), 10);
    FH_EXPECT(fh::game::math::fx_abs(w.player(16).pos.y) > w.pitchHalfY());   // he has left the field
}

FH_TEST(law12_excessive_force_is_sent_off_and_stays_off) {
    World w = foulWorld(11, 0, 1000);
    const auto ev = foulBy(w, 5, 16);
    FH_EXPECT(has(ev, MatchEventType::SendingOff));
    FH_EXPECT(w.sentOff(16));
    FH_EXPECT_EQ(w.redCards(1), 1u);
    const Vec3 at = w.player(16).pos;
    MoveIntent run; run.move = Vec2{Fixed64::zero(), Fixed64::one()};   // his brain or a human pushes him back on
    for (int k = 0; k < 60; ++k) { w.setIntent(16, run); w.setAction(16, Action::Tackle); w.tick(); }
    FH_EXPECT_EQ(w.player(16).pos.x.raw, at.x.raw);
    FH_EXPECT_EQ(w.player(16).pos.y.raw, at.y.raw);
}

FH_TEST(law12_keeper_sent_off_the_nearest_man_takes_the_gloves) {
    World w = foulWorld(11, 0, 1000);
    foulBy(w, 5, 11);                             // team 1's keeper fouls on halfway
    FH_EXPECT(w.sentOff(11));
    FH_EXPECT(!w.isKeeper(11));
    // team 1 defends +x: its man nearest x = 52.5 is slot 21 (x = 35)
    FH_EXPECT(w.isKeeper(21));
    int keepers = 0;
    for (SlotIndex s = 11; s < 22; ++s) keepers += w.isKeeper(s) ? 1 : 0;
    FH_EXPECT_EQ(keepers, 1);
}

FH_TEST(law3_below_seven_the_match_is_abandoned) {
    World w = foulWorld(7, 0, 1000);              // seven a side: the first man off leaves six
    const auto ev = foulBy(w, 3, 9);
    FH_EXPECT(has(ev, MatchEventType::SendingOff));
    FH_EXPECT(has(ev, MatchEventType::Abandoned));
    FH_EXPECT(has(ev, MatchEventType::FullTime));
    FH_EXPECT_EQ(w.abandonedMatches(), 1u);
    FH_EXPECT(!w.sentOff(9));                     // the next match: everyone back, a clean record
    FH_EXPECT_EQ(w.onField(1), 7);
    FH_EXPECT(w.isKeeper(7));
}
