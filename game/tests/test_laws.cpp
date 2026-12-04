// game/tests/test_laws.cpp
//
// The Laws of the Game as the engine holds them (migs 5370 / 5374 / 5375):
// Law 1 core::Pitch, Law 2 core::MatchBall, Law 3.1 core::TeamSize. With no DB
// rows each falls back to the Law's own numbers; with rows it takes them.

#include "test_harness.hpp"
#include "core/MatchBall.hpp"
#include "core/Pitch.hpp"
#include "core/TeamSize.hpp"

using namespace fh::game::core;
using fh::game::math::Fixed64;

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

FH_TEST_MAIN()
