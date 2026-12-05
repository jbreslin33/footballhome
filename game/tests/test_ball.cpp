// game/tests/test_ball.cpp
//
// G1 ball mechanics: roll decay + rest snap, kick-alive runway, gravity +
// bounce, first-touch capture rules, glue carry, kicks, arcade walls, goal
// detection + kickoff reset. All through the public World API — the same
// surface the server drives.

#include "test_harness.hpp"
#include "core/BallFlight.hpp"
#include "core/CanonicalHash.hpp"
#include "core/World.hpp"
#include "math/FixedMath.hpp"

#include <cmath>
#include <cstdio>
#include <utility>

using namespace fh::game::core;
using fh::game::math::Fixed64;
using fh::game::math::Vec2;
using fh::game::math::Vec3;

namespace {

World makeWorld(std::uint8_t n = 2) {
    World w{n, Fixed64::fromInt(6), Fixed64::fromInt(52), Fixed64::fromInt(34)};
    // Park players far from the centre so the ball stays free unless a
    // test moves someone in.
    for (std::uint8_t i = 0; i < n; ++i) {
        w.placePlayer(i, Vec3{Fixed64::fromInt(-40 + i * 5),
                              Fixed64::fromInt(30), Fixed64::zero()},
                      Vec2{Fixed64::one(), Fixed64::zero()});
    }
    return w;
}

MoveIntent east() {
    MoveIntent m;
    m.move = Vec2{Fixed64::one(), Fixed64::zero()};
    return m;
}
MoveIntent idle() { return MoveIntent{}; }

// Walk slot 0 onto the centre spot and capture the ball.
void captureBall(World& w) {
    w.placePlayer(0, Vec3{Fixed64::fromFraction(-3, 10), Fixed64::zero(),
                          Fixed64::zero()},
                  Vec2{Fixed64::one(), Fixed64::zero()});
    w.tick();  // capture fires: ball at origin is within 0.3 m
}

}  // namespace

FH_TEST(free_ball_at_rest_stays_put) {
    World w = makeWorld();
    for (int i = 0; i < 30; ++i) w.tick();
    FH_EXPECT_EQ(w.ball().pos.x.raw, 0);
    FH_EXPECT_EQ(w.ball().pos.z.raw, 0);
    FH_EXPECT(!w.ball().owner.has_value());
}

FH_TEST(capture_within_radius_slow_ball) {
    World w = makeWorld();
    captureBall(w);
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT_EQ(*w.ball().owner, 0);
}

FH_TEST(nearest_player_wins_capture_tie_by_lower_slot) {
    World w = makeWorld(3);
    // Slot 2 closer than slot 1; both in radius.
    w.placePlayer(1, Vec3{Fixed64::fromFraction(4, 10), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{Fixed64::one(), {}});
    w.placePlayer(2, Vec3{Fixed64::fromFraction(2, 10), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{Fixed64::one(), {}});
    w.giveBall(0); w.placeBall(BallState{});   // open play, the ball free at the centre (not a kick-off: Law 8.1)
    w.tick();
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT_EQ(*w.ball().owner, 2);
}

FH_TEST(carry_glues_ball_ahead_of_facing) {
    World w = makeWorld();
    captureBall(w);
    w.setIntent(0, idle());
    w.tick();
    // Facing east: ball sits kBallCarryLead ahead of the owner's x.
    const auto& o = w.player(0);
    FH_EXPECT_EQ(w.ball().pos.x.raw, (o.pos.x + kBallCarryLead).raw);
    FH_EXPECT_EQ(w.ball().pos.y.raw, o.pos.y.raw);
}

FH_TEST(dribble_moves_ball_with_player) {
    World w = makeWorld();
    captureBall(w);
    w.setIntent(0, east());
    const auto bx0 = w.ball().pos.x.raw;
    for (int i = 0; i < 30; ++i) w.tick();
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT(w.ball().pos.x.raw > bx0);
}

FH_TEST(ground_kick_releases_ball_east) {
    World w = makeWorld();
    captureBall(w);
    w.setIntent(0, idle());  // kick along facing (east)
    w.setAction(0, Action::GroundKick);
    w.tick();
    FH_EXPECT(!w.ball().owner.has_value());
    FH_EXPECT_EQ(w.ball().vel.y.raw, 0);
    FH_EXPECT(w.ball().vel.x > Fixed64::fromInt(10));  // ~14 minus one decay
    FH_EXPECT_EQ(w.ball().pos.z.raw, 0);
}

// G5.57 (DESIGN §8.158): a ground kick weighted to DIE carry_m away comes to
// rest there (dieAtSpeed); the plain weighted kick of the same carry runs on.
FH_TEST(die_at_ground_kick_stops_near_carry) {
    for (int d : {8, 15, 25}) {
        World w = makeWorld();
        captureBall(w);
        w.setIntent(0, idle());
        const double x0 = w.ball().pos.x.toDouble();
        w.setAction(0, Action::GroundKick, static_cast<std::uint8_t>(d), 0xFF, false, nullptr, Fixed64::zero(), true);
        for (int i = 0; i < 900; ++i) w.tick();
        const double rolled = w.ball().pos.x.toDouble() - x0;
        std::printf("die-at %d m: rolled %.2f m\n", d, rolled);
        FH_EXPECT(rolled > d - 1.5 && rolled < d + 1.5);
    }
}

FH_TEST(kicked_ball_cannot_be_instantly_recaptured) {
    World w = makeWorld();
    captureBall(w);
    w.setAction(0, Action::GroundKick);
    w.tick();
    w.tick();
    // Ball is fast (>> capture max) even while still near the kicker.
    FH_EXPECT(!w.ball().owner.has_value());
}

FH_TEST(lofted_kick_rises_then_bounces_then_stops) {
    World w = makeWorld();
    captureBall(w);
    w.setIntent(0, idle());
    w.setAction(0, Action::LoftedKick);
    w.tick();
    FH_EXPECT(w.ball().vel.z.raw > 0);

    bool airborne_seen = false, bounced = false;
    Fixed64 max_z{};
    for (int i = 0; i < 400; ++i) {
        const auto z_before = w.ball().pos.z;
        const auto vz_before = w.ball().vel.z;
        w.tick();
        if (w.ball().pos.z.raw > 0) airborne_seen = true;
        if (w.ball().pos.z > max_z) max_z = w.ball().pos.z;
        if (z_before.raw > 0 && w.ball().pos.z.raw == 0 &&
            vz_before.raw < 0 && w.ball().vel.z.raw > 0) {
            bounced = true;
        }
    }
    FH_EXPECT(airborne_seen);
    FH_EXPECT(bounced);
    FH_EXPECT(max_z > Fixed64::one());  // a real loft, not a scuff
    // Long after: grounded and (at least vertically) settled.
    FH_EXPECT_EQ(w.ball().pos.z.raw, 0);
    FH_EXPECT_EQ(w.ball().vel.z.raw, 0);
}

FH_TEST(rolling_ball_decays_to_rest_after_runway) {
    World w = makeWorld();
    captureBall(w);
    w.setAction(0, Action::GroundKick);
    w.tick();
    // 14 m/s with 1.3%/tick decay reaches the 0.01 floor in ~18 s; the
    // 2 s kick-alive runway must NOT keep it alive forever.
    for (int i = 0; i < 30 * 60; ++i) w.tick();
    FH_EXPECT_EQ(w.ball().vel.x.raw, 0);
    FH_EXPECT_EQ(w.ball().vel.y.raw, 0);
}

FH_TEST(goal_scores_and_resets_kickoff) {
    World w = makeWorld();
    // Put the carrier near the east goal and shoot straight at it.
    captureBall(w);
    w.placePlayer(0, Vec3{Fixed64::fromInt(45), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{Fixed64::one(), {}});
    w.tick();  // glue to new spot
    w.setAction(0, Action::GroundKick);
    w.tick();

    bool scored = false;
    std::uint8_t team = 99;
    for (int i = 0; i < 90 && !scored; ++i) {
        for (const MatchEvent& e : w.tick())
            if (e.type == MatchEventType::Goal) { scored = true; team = e.team; }
    }
    FH_EXPECT(scored);
    FH_EXPECT_EQ(team, 0);  // crossed +x: home scores
    // Kickoff reset: ball free at the centre spot.
    FH_EXPECT(!w.ball().owner.has_value());
    FH_EXPECT_EQ(w.ball().pos.x.raw, 0);
    FH_EXPECT_EQ(w.ball().pos.y.raw, 0);
}

FH_TEST(wide_shot_bounces_off_wall_not_goal) {
    World w = makeWorld();
    captureBall(w);
    // Near the east line but WAY outside the mouth (y = 20).
    w.placePlayer(0, Vec3{Fixed64::fromInt(45), Fixed64::fromInt(20),
                          Fixed64::zero()}, Vec2{Fixed64::one(), {}});
    w.tick();
    w.setAction(0, Action::GroundKick);
    w.tick();
    bool scored = false;
    bool restarted = false;
    std::uint8_t restart_to = 99;
    for (int i = 0; i < 120; ++i) {
        for (const MatchEvent& e : w.tick()) {
            if (e.type == MatchEventType::Goal) scored = true;
            if (e.type == MatchEventType::GoalKick) {
                restarted = true;
                restart_to = e.team;
            }
        }
    }
    FH_EXPECT(!scored);
    // G3: the wide shot crosses the end line → goal kick to the DEFENDING
    // team (away defends +x), ball dead on their 6-metre spot.
    FH_EXPECT(restarted);
    FH_EXPECT_EQ(restart_to, 1);
    FH_EXPECT_EQ(w.restartTeam(), 1);
}

FH_TEST(non_owner_action_never_kicks) {
    World w = makeWorld();
    captureBall(w);
    w.setAction(1, Action::GroundKick);  // slot 1 doesn't own the ball
    w.tick();
    FH_EXPECT(w.ball().owner.has_value());  // still carried by slot 0
}

FH_TEST(ball_determinism_two_runs_identical) {
    auto run = []() {
        World w = makeWorld();
        captureBall(w);
        w.setIntent(0, east());
        for (int i = 0; i < 20; ++i) w.tick();
        w.setAction(0, Action::LoftedKick);
        for (int i = 0; i < 300; ++i) w.tick();
        return canonicalHash(w);
    };
    const auto a = run(), b = run();
    FH_EXPECT_EQ(a, b);
    std::printf("ball sequence hash: 0x%016llx\n",
                static_cast<unsigned long long>(a));
}

// G4.87 air drag [Goff & Carré 2009]: the solved launch lands the loft at its
// carry; drag makes it a harder strike than the drag-free v = sqrt(g·d/2r)
// and it comes down slower than it went up.
FH_TEST(ball_flight_drag_loft_lands_at_carry) {
    ModelParams drag_only;   // G5.156: the drag law alone (no backspin lift)
    drag_only.setMilli("physics.ball.lift_coeff", 0);
    const BallFlight f(drag_only);
    FH_EXPECT_GT(f.k(), Fixed64::fromFraction(9, 1000));    // ≈ 0.0105 / m
    FH_EXPECT_LT(f.k(), Fixed64::fromFraction(12, 1000));
    for (int c : {10, 30, 50}) {
        const Fixed64 v = f.launchSpeed(Fixed64::fromInt(c));
        const Fixed64 r = f.ratio(Fixed64::fromInt(c));   // G5.84: the angle by carry
        const Fixed64 vacuum = fx_sqrt(kGravity * Fixed64::fromInt(c) / (r * 2));
        FH_EXPECT_GT(v, vacuum);
        Vec3 vel{v, Fixed64::zero(), v * r}, pos{};
        int ticks = 0;
        while (ticks < 600) {
            f.step(vel);
            vel.z -= kGravity * kTickDt;
            pos += vel * kTickDt;
            ++ticks;
            if (pos.z.raw < 0) break;
        }
        const Fixed64 miss = fx_abs(pos.x - Fixed64::fromInt(c));
        FH_EXPECT_LT(miss, Fixed64::fromFraction(1, 2));
        FH_EXPECT_LT(vel.x, v);   // horizontal speed lost to the air
        FH_EXPECT_EQ(Fixed64::fromInt(ticks) * kTickDt, f.flightTime(Fixed64::fromInt(c)));
        std::printf("loft %d m: strike %.1f m/s (vacuum %.1f), lands at %.1f m/s after %.2f s\n", c, v.toDouble(),
                    vacuum.toDouble(), vel.x.toDouble(), f.flightTime(Fixed64::fromInt(c)).toDouble());
    }
}

// G5.84 (§8.185): a loft is back down through 0.5 m at the real time for its
// carry (DFL, benchmarks_tracking_chip.py since G5.154: 1.92 s at 25 m, 3.56 at 60), the
// angle steeper than the old flat 27° there; off, the flat law; a throw-in keeps
// the flat law either way.
FH_TEST(ball_flight_loft_time_by_carry) {
    const BallFlight f;
    for (auto [c, want] : {std::pair{25, 1.92}, std::pair{35, 2.36}, std::pair{45, 2.84}, std::pair{60, 3.56}}) {
        const Fixed64 v = f.launchSpeed(Fixed64::fromInt(c)), r = f.ratio(Fixed64::fromInt(c));
        Vec3 vel{v, Fixed64::zero(), v * r}, pos{};
        int ticks = 0, down = -1;
        while (ticks < 600) {
            f.step(vel, f.spins(Fixed64::fromInt(c)));
            vel.z -= kGravity * kTickDt;
            pos += vel * kTickDt;
            ++ticks;
            if (down < 0 && vel.z.raw < 0 && pos.z < Fixed64::fromFraction(1, 2)) down = ticks;
            if (pos.z.raw < 0) break;
        }
        FH_EXPECT_LT(std::abs(down / 30.0 - want), 0.05);
        std::printf("loft %d m: %.1f deg at %.1f m/s, down at %.2f s (real %.2f)\n", c, std::atan(r.toDouble()) * 57.29578,
                    v.toDouble(), down / 30.0, want);
    }
    ModelParams off;
    off.setMilli("physics.ball.loft_time_on", 0);
    off.setMilli("physics.ball.lift_coeff", 0);
    const BallFlight flat(off);
    FH_EXPECT_EQ(flat.ratio(Fixed64::fromInt(35)), kLoftLaunchRatio);
    FH_EXPECT_EQ(flat.launchSpeed(Fixed64::fromInt(35)), flat.throwSpeed(Fixed64::fromInt(35)));
    FH_EXPECT_EQ(flat.throwSpeed(Fixed64::fromInt(20)), f.throwSpeed(Fixed64::fromInt(20)));   // a throw-in has no backspin
}

// G5.155 (§8.260): each flight level lands at its real landing time for the carry (DFL p10 / p30 /
// p50 / p70 / p90, benchmarks_tracking_chip.py), flatter to higher in order; off, every level the p50.
FH_TEST(ball_flight_levels_spread_by_carry) {
    const BallFlight f;
    FH_EXPECT(f.spread());
    static const double kWant[2][BallFlight::kLevels] = {{1.20, 1.52, 1.92, 2.28, 3.24}, {2.28, 2.60, 2.84, 3.12, 3.84}};
    const int carry[2] = {25, 45};
    for (int b = 0; b < 2; ++b) {
        Fixed64 prev{};
        for (int l = 0; l < BallFlight::kLevels; ++l) {
            const Fixed64 v = f.launchSpeed(Fixed64::fromInt(carry[b]), l), r = f.ratio(Fixed64::fromInt(carry[b]), l);
            Vec3 vel{v, Fixed64::zero(), v * r}, pos{};
            int ticks = 0, down = -1;
            while (ticks < 600) {
                f.step(vel, f.spins(Fixed64::fromInt(carry[b]), l));
                vel.z -= kGravity * kTickDt;
                pos += vel * kTickDt;
                ++ticks;
                if (down < 0 && vel.z.raw < 0 && pos.z < Fixed64::fromFraction(1, 2)) down = ticks;
                if (pos.z.raw < 0) break;
            }
            FH_EXPECT_LT(std::abs(down / 30.0 - kWant[b][l]), 0.05);
            FH_EXPECT_LT(std::abs(pos.x.toDouble() - carry[b]), 0.6);
            FH_EXPECT_GT(r, prev);
            prev = r;
            std::printf("loft %d m level %d%s: %.1f deg at %.1f m/s, down at %.2f s (real %.2f), bounces at %.1f m\n", carry[b], l,
                        f.spins(Fixed64::fromInt(carry[b]), l) ? " (backspin)" : "",
                        std::atan(r.toDouble()) * 57.29578, v.toDouble(), down / 30.0, kWant[b][l], pos.x.toDouble());
        }
    }
    ModelParams off;
    off.setMilli("physics.ball.loft_spread_on", 0);
    const BallFlight one(off);
    FH_EXPECT(!one.spread());
    FH_EXPECT_EQ(one.ratio(Fixed64::fromInt(25), 0), f.ratio(Fixed64::fromInt(25)));
    FH_EXPECT_EQ(one.ratio(Fixed64::fromInt(25), 4), f.ratio(Fixed64::fromInt(25)));
}

// G5.156 (§8.261): an aimed loft carries backspin lift — for the same time in the air it tops out
// lower than the drag law alone would (real peak / (g·t²/8) at the median flight, DFL
// benchmarks_tracking_chip.py: 35 m 0.76, 45 m 0.68, 60 m 0.63) and still bounces at its carry.
FH_TEST(ball_flight_backspin_lift_holds_it_lower) {
    const BallFlight f;
    FH_EXPECT(f.lifts());
    static const double kReal[3] = {0.76, 0.68, 0.63};
    const int carry[3] = {35, 45, 60};
    for (int b = 0; b < 3; ++b) {
        const Fixed64 v = f.launchSpeed(Fixed64::fromInt(carry[b])), r = f.ratio(Fixed64::fromInt(carry[b]));
        Vec3 vel{v, Fixed64::zero(), v * r}, pos{};
        int ticks = 0, down = -1;
        Fixed64 pk{};
        while (ticks < 600) {
            f.step(vel, true);
            vel.z -= kGravity * kTickDt;
            pos += vel * kTickDt;
            ++ticks;
            if (pos.z > pk) pk = pos.z;
            if (down < 0 && vel.z.raw < 0 && pos.z < Fixed64::fromFraction(1, 2)) down = ticks;
            if (pos.z.raw < 0) break;
        }
        const double t = down / 30.0, hr = pk.toDouble() / (9.81 * t * t / 8);
        FH_EXPECT_LT(std::abs(hr - kReal[b]), 0.08);
        FH_EXPECT_LT(std::abs(pos.x.toDouble() - carry[b]), 0.6);
        std::printf("loft %d m with backspin: %.1f deg, peak %.1f m, down at %.2f s, peak/(g t^2/8) %.2f (real %.2f)\n", carry[b],
                    std::atan(r.toDouble()) * 57.29578, pk.toDouble(), t, hr, kReal[b]);
    }
    // a ball without backspin (a header, a deflection) takes no lift
    Vec3 a{Fixed64::fromInt(20), Fixed64::zero(), Fixed64::fromInt(10)}, b2 = a;
    f.step(a, false);
    ModelParams drag_only;
    drag_only.setMilli("physics.ball.lift_coeff", 0);
    BallFlight(drag_only).step(b2, true);
    FH_EXPECT_EQ(a.z, b2.z);
}

FH_TEST_MAIN()
