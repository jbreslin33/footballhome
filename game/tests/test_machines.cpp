// game/tests/test_machines.cpp — ai/concepts/Machines: a player's concept machines, each in one
// state, asleep ("nothing to do") until it has something to do, several awake at once.

#include "test_harness.hpp"
#include "ai/concepts/Machines.hpp"

using namespace fh::game;
using fh::game::math::Fixed64;
using fh::game::math::Vec2;
namespace co = fh::game::ai::concepts;

namespace {
Vec2 v(int x, int y) { return Vec2{Fixed64::fromInt(x), Fixed64::fromInt(y)}; }
co::MachineSense defending(co::Job job) { co::MachineSense s; s.job = job; s.their_ball = true; return s; }
}  // namespace

// The marking scheme: asleep with our ball; zonal while the block has him marking; watching his
// direct opponent otherwise; free (the spare man) with nobody.
FH_TEST(marking_scheme_states) {
    co::PlayerMachines m;
    co::MachineSense s;  // our ball
    s.job = co::Job::Hold;
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Marking).state, co::marking::Asleep);
    s = defending(co::Job::Mark); s.mark = 14; s.direct = 14;
    m.update(1, s, 0);
    FH_EXPECT_EQ(m.of(1, co::MachineId::Marking).state, co::marking::Zonal);
    FH_EXPECT_EQ(m.of(1, co::MachineId::Marking).other, 14);
    s = defending(co::Job::Hold); s.direct = 12;
    m.update(2, s, 0);
    FH_EXPECT_EQ(m.of(2, co::MachineId::Marking).state, co::marking::Watching);
    s = defending(co::Job::Hold);
    m.update(3, s, 0);
    FH_EXPECT_EQ(m.of(3, co::MachineId::Marking).state, co::marking::Free);
}

// Pressing distance is ON the whole time his side defends and he has a man; it STEPS only when
// he holds his place, his man is out of reach AND a side has the dial on. With no dial it never
// steps, and its proposal moves nothing — the sim as it was.
FH_TEST(pressing_distance_on_while_defending_steps_only_with_the_dial) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Hold);
    s.direct = 15; s.step = v(3, 0);
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressingDistance).state, co::pdist::On);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressingDistance).other, 15);
    Vec2 t = v(-30, 0);
    FH_EXPECT(!m.bendHold(0, s.step, Fixed64::one(), t));
    FH_EXPECT(t.x == Fixed64::fromInt(-30));
    s.press_hold = Fixed64::one();
    m.update(0, s, 1);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressingDistance).state, co::pdist::Stepping);
    FH_EXPECT(m.bendHold(0, s.step, Fixed64::fromFraction(1, 2), t));
    FH_EXPECT(t.x == Fixed64::fromFraction(-57, 2));   // half the 3 m step
}

// Commitment: awake, a machine stays awake hold_ticks even if the reason blinks away — but it
// leaves at once when what it lives in has gone (he stopped holding his place).
FH_TEST(an_awake_machine_is_committed_but_leaves_with_its_state) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Hold);
    s.direct = 15; s.step = v(3, 0); s.press_hold = Fixed64::one();
    m.update(0, s, 100);
    s.step = v(0, 0);                       // in reach for one tick
    m.update(0, s, 101);
    FH_EXPECT(m.awake(0, co::MachineId::PressingDistance));
    m.update(0, s, 100 + m.params().hold_ticks);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressingDistance).state, co::pdist::On);   // back to just on
    s.step = v(3, 0);
    m.update(0, s, 200);
    s.job = co::Job::Press;                 // he became the presser: pressing distance is not his business now
    m.update(0, s, 201);
    FH_EXPECT(!m.awake(0, co::MachineId::PressingDistance));
    s.job = co::Job::Hold; s.their_ball = false;   // our ball: asleep
    m.update(0, s, 300);
    FH_EXPECT(!m.awake(0, co::MachineId::PressingDistance));
}

// The cover shadow: someone hidden behind him just from where he stands is HIDING (passive); the
// presser with the dial on and a receiver to hide is ON THE LANE, and bends onto it.
FH_TEST(cover_shadow_hiding_and_on_the_lane) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Hold);
    s.hidden = 1u << 17;
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::CoverShadow).state, co::shadow::Hiding);
    FH_EXPECT_EQ(m.of(0, co::MachineId::CoverShadow).other, 17);
    s = defending(co::Job::Press); s.screen = 16;
    m.update(1, s, 0);
    FH_EXPECT_EQ(m.of(1, co::MachineId::CoverShadow).state, co::shadow::Asleep);   // no dial: he presses goal-side as fitted
    s.shadow_press = Fixed64::one();
    m.update(1, s, 1);
    FH_EXPECT_EQ(m.of(1, co::MachineId::CoverShadow).state, co::shadow::OnTheLane);
    // Carrier at the origin, receiver 12 m up the touchline (+y), stand-off 3 m: onto (0, 3).
    Vec2 t = v(-3, 0);
    FH_EXPECT(m.bendPress(1, v(0, 0), Fixed64::fromInt(3), v(0, 12), Fixed64::one(), t));
    FH_EXPECT(t.x == Fixed64::zero() && t.y == Fixed64::fromInt(3));
}

// Two machines awake at once: the presser hiding a man (cover shadow) while his marking scheme
// says he is watching his direct opponent.
FH_TEST(several_awake_at_once) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Press);
    s.direct = 13; s.screen = 16; s.shadow_press = Fixed64::one();
    m.update(0, s, 0);
    FH_EXPECT(m.awake(0, co::MachineId::CoverShadow));
    FH_EXPECT(m.awake(0, co::MachineId::Marking));
}

// The second five follow what the engine is doing: the presser's PRESS machine is on his carrier,
// the loose ball's man is GOING, the second man DOUBLE-TEAMS, the deeper centre-back COVERS, and a
// man whose place is behind him RECOVERS — each asleep otherwise.
FH_TEST(press_loose_ball_double_team_cover_recover) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Press); s.carrier = 18; s.carrier_pos = v(10, 0);   // 10 m off: still approaching (11/27)
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Press).state, co::press::Closing);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Press).other, 18);
    s.job = co::Job::Hold;
    m.update(0, s, 1);
    FH_EXPECT(!m.awake(0, co::MachineId::Press));            // leaves with his job: no commitment needed
    s = defending(co::Job::Chase);
    m.update(1, s, 0);
    FH_EXPECT(m.awake(1, co::MachineId::LooseBall));
    s = defending(co::Job::DoubleTeam); s.carrier = 16;
    m.update(2, s, 0);
    FH_EXPECT_EQ(m.of(2, co::MachineId::DoubleTeam).other, 16);
    s = defending(co::Job::Hold); s.cover = true; s.behind = true;
    m.update(3, s, 0);
    FH_EXPECT(m.awake(3, co::MachineId::Cover));
    FH_EXPECT(m.awake(3, co::MachineId::Recover));             // two at once: covering AND getting back
    s.their_ball = false;
    m.update(3, s, 1);
    FH_EXPECT(!m.awake(3, co::MachineId::Cover) && !m.awake(3, co::MachineId::Recover));
}

// Marking a man the block gave him: that man is his man for pressing distance too.
FH_TEST(pressing_distance_follows_the_man_he_marks) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Mark);
    s.mark = 19; s.direct = -1;
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressingDistance).state, co::pdist::On);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressingDistance).other, 19);
}

FH_TEST_MAIN()

// 11/27 — the possession read: his own phase read, the loose ball (who looks like getting it), the dead ball.
FH_TEST(possession_read_states) {
    co::PlayerMachines m;
    co::MachineSense s;
    s.phase = 0; m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PossessionRead).state, co::possread::Ours);
    s.phase = 3; m.update(0, s, 1);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PossessionRead).state, co::possread::TheirsWon);
    s.phase = 2; s.loose = 0; m.update(0, s, 2);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PossessionRead).state, co::possread::Loose5050);
    s.loose = 1; m.update(0, s, 3);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PossessionRead).state, co::possread::LooseOurs);
    s.loose = -2; s.phase = 5; m.update(0, s, 4);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PossessionRead).state, co::possread::DeadTheirs);
}

// 11/27 — the press: approach (closing) then arrival (within arrive_m); the way he approaches
// (straight / blind side / curved onto the lane) and how he arrives (stop short / follow through).
FH_TEST(press_approach_arrival_way_and_duel) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Press);
    s.carrier = 20; s.carrier_pos = v(0, 0); s.carrier_face = v(1, 0);
    s.me = v(10, 0); s.my_vel = v(-6, 0);   // in front of the way he faces, 10 m out
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Press).state, co::press::Closing);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressWay).state, co::pressway::Straight);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressArrival).state, co::arrival::Asleep);
    s.me = v(-10, 0); s.my_vel = v(6, 0);   // behind him: his blind side
    m.update(0, s, 1);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressWay).state, co::pressway::BlindSide);
    s.me = v(-2, 0); s.my_vel = v(1, 0);    // 2 m off, slowing: arriving, stopping short; a duel, containing
    m.update(0, s, 2);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Press).state, co::press::Arriving);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressWay).state, co::pressway::Asleep);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressArrival).state, co::arrival::StopShort);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Duel).state, co::duel::Contain);
    s.my_vel = v(6, 0); s.carrier_vel = v(5, 0);   // still running in, and he goes: follow through, run with him
    m.update(0, s, 3);
    FH_EXPECT_EQ(m.of(0, co::MachineId::PressArrival).state, co::arrival::FollowThrough);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Duel).state, co::duel::RunWithHim);
    s = defending(co::Job::Hold);           // not his job: all asleep
    m.update(0, s, 30);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Press).state, co::press::Asleep);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Duel).state, co::duel::Asleep);
}

// 11/28 Pass 1 — Shape follows his own read in every phase and never sleeps once he has one; the
// transition machines wake only in their window (just lost / just won) and say what he is doing.
FH_TEST(shape_follows_his_read_every_phase) {
    co::PlayerMachines m;
    co::MachineSense s; s.job = co::Job::Hold;
    const std::uint8_t want[6] = {co::shape::InOurShape, co::shape::Spreading, co::shape::InBlock,
                                  co::shape::GettingBack, co::shape::OurRestart, co::shape::TheirRestart};
    for (std::uint8_t ph = 0; ph < 6; ++ph) { s.phase = ph; m.update(0, s, ph); FH_EXPECT_EQ(m.of(0, co::MachineId::Shape).state, want[ph]); }
    s.job = co::Job::Press; s.phase = 2;    // another job drives him: Shape still says where he belongs
    m.update(0, s, 10);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Shape).state, co::shape::InBlock);
    s.phase = 0xFF;                         // no read yet (before the kick-off)
    m.update(0, s, 11);
    FH_EXPECT_EQ(m.of(0, co::MachineId::Shape).state, co::shape::Asleep);
}

FH_TEST(just_lost_win_it_back_counter_press_recover_delay) {
    co::PlayerMachines m;
    co::MachineSense s = defending(co::Job::Other);
    s.phase = 3; s.sg = Fixed64::one(); s.ball = v(0, 0); s.carrier = 20; s.carrier_pos = v(0, 0);
    s.me = v(5, 0); s.d_ball = Fixed64::fromInt(5); s.ball_rank = 1;        // nearest, 5 m: win it straight back
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::JustLost).state, co::lost::WinItBack);
    s.me = v(-10, 0); s.d_ball = Fixed64::fromInt(10); s.ball_rank = 2; s.my_vel = v(4, 0);   // second, going at it
    m.update(1, s, 0);
    FH_EXPECT_EQ(m.of(1, co::MachineId::JustLost).state, co::lost::CounterPress);
    s.me = v(20, 5); s.d_ball = Fixed64::fromInt(21); s.ball_rank = 6; s.my_vel = v(-5, 0);   // ahead of it, running back
    m.update(2, s, 0);
    FH_EXPECT_EQ(m.of(2, co::MachineId::JustLost).state, co::lost::RecoverFromAhead);
    s.me = v(-4, 0); s.my_vel = v(-1, 0);   // goal-side of the carrier, 4 m, backing off: delay
    m.update(3, s, 0);
    FH_EXPECT_EQ(m.of(3, co::MachineId::JustLostWays).state, co::lostways::Delay);
    FH_EXPECT_EQ(m.of(3, co::MachineId::JustLostWays).other, 20);
    s.phase = 2;                            // the window has gone: asleep at once
    m.update(0, s, 1);
    FH_EXPECT_EQ(m.of(0, co::MachineId::JustLost).state, co::lost::Asleep);
}

FH_TEST(just_won_strike_flank_push_up_spread) {
    co::PlayerMachines m;
    co::MachineSense s; s.job = co::Job::Other; s.phase = 1; s.sg = Fixed64::one(); s.ball = v(0, 0);
    s.me = v(10, 5); s.my_vel = v(6, 0);    // ahead, sprinting forward, central: strike
    m.update(0, s, 0);
    FH_EXPECT_EQ(m.of(0, co::MachineId::JustWon).state, co::won::Strike);
    s.me = v(10, 25);                       // the same, out wide: into the empty flank
    m.update(1, s, 0);
    FH_EXPECT_EQ(m.of(1, co::MachineId::JustWon).state, co::won::EmptyFlank);
    s.me = v(-15, 0); s.my_vel = v(3, 0);   // behind it, moving up: escape, then push up
    m.update(2, s, 0);
    FH_EXPECT_EQ(m.of(2, co::MachineId::JustWon).state, co::won::EscapePushUp);
    s.me = v(-1, 10); s.my_vel = v(0, 3);   // spreading away sideways: make the pitch big
    m.update(3, s, 0);
    FH_EXPECT_EQ(m.of(3, co::MachineId::JustWon).state, co::won::MakeBig);
    s.job = co::Job::Keeper; s.me = v(10, 5); s.my_vel = v(6, 0);   // never the keeper
    m.update(4, s, 0);
    FH_EXPECT_EQ(m.of(4, co::MachineId::JustWon).state, co::won::Asleep);
}
