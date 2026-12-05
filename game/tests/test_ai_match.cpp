// game/tests/test_ai_match.cpp
//
// G2 AI + formations: anchors stay on the pitch, brains are deterministic
// and pure, an AI-vs-AI match flows (possession happens, nobody leaves the
// pitch, the sim completes), and the standing 3v3 + 11v11 goldens enforce
// slot-count agnosticism forever (DESIGN.md §3).

#include "test_harness.hpp"
#include "ai/Brain.hpp"
#include "ai/Formation.hpp"
#include "core/CanonicalHash.hpp"
#include "core/World.hpp"

#include <cstdlib>
#include <cstdio>

using namespace fh::game;
using core::World;
using math::Fixed64;
using math::Vec2;
using math::Vec3;

namespace {

const Fixed64 kHX = Fixed64::fromFraction(105, 2);
const Fixed64 kHY = Fixed64::fromInt(34);

// Locked after the first green run (G2.6); placeholder 0 fails loudly.
// Re-locked G4.65 (2026-10-26): a marker never tucks or chains more than
// max_off_man_m off his own man (mark-position cap, jump-the-pass chain).
// Re-locked G4.67 (2026-10-26): near-tight-far-zone — tight near the ball,
// off toward the middle far from it.
// Re-locked G4.80 (2026-10-27): brake to arrive, braking on its own τ,
// semi-pro shape pull 0, the block moves up with its own ball; the
// shape keeps its phase while our own pass is in the air (G4.80b).
// Re-locked G4.81 (2026-10-28): a pass names the man it's for (the rest
// let it run, half a second through the passer's mates), ground passes are
// weighted to arrive at 6 m/s and led into a moving man's path, and a
// receiver who misses the read steps onto its line instead of holding shape.
// Re-locked G4.82 (2026-10-28): the led pass is re-read before it's
// struck (unsafe led = the ball he checked).
// Re-locked G4.84 (2026-10-28): firm passes (arrive 9 m/s) and a race to a
// moving ball brakes to arrive ON TIME.
// Re-locked G4.85 (2026-10-29): reaction is each player's own (hashed in his
// body), charged once from the kick; our ball is met at a pace he can hold.
// Re-locked G4.86 (2026-10-29): passSafe runs the flight read's own race;
// a ball he reads as ground is one he won't loft; G4.86b a loft is raced too.
// Re-locked G4.87 (2026-10-29): air drag on the ball in flight (BallFlight).
// Re-locked G4.88 (2026-10-29): the officials are bodies on the pitch
// (hashed) and the assistant's offside call stands.
// G4.87 + G4.88 together:
// G4.90: the assistant shadows the line, aiming level (no slack beyond).
// G5.2: the ball out is the officials' call; restarts held until played.
// G4.89: Law 11 on every pass (no ball to a man read offside).
// Re-locked G5.21 (2026-11-05): the G4 defending chain deleted; out of
// possession = the phase + player state machines, the block at real spots.
// Re-locked G5.22 (2026-11-05): the whole old brain purged; in possession and
// the keeper rebuilt as player states (support at real spots, on-ball by data).
// Re-locked G5.23 (2026-11-05): levels, skill bands, sheets deleted; the hash
// mixes every player's skill.
// Re-locked G5.25 (2026-11-05): the pass policy and the press stand-off from
// real data; a keeper takes the ball played back to him.
// Re-locked G5.27 (2026-11-05): the ball in behind (DFL), the runner keeps his run, a ball at rest
// nobody can reach in the race horizon is our nearest man's.
// Re-locked G5.28 (2026-11-05): detNoise finalized (splitmix64 — channels were correlated);
// fouls and free kicks (Law 12); the kick-off after a goal waits a real roll.
// Re-locked G5.29 (2026-11-05): he carries the ball through the hold; the brain's kick goes at its aim.
// Re-locked G5.30 (2026-11-06): the block shifts on where the ball is going and runs with its moving spot.
// Re-locked G5.33 (2026-11-06): the block spot is the real SETTLED table (6 s+ since it lost it).
// Re-locked G5.38 (2026-11-06): the block narrows toward its goal (real settled widths by role and band).
// Re-locked G5.39 (2026-11-06): the presser arrives at his spot at the carrier's speed.
// Re-locked G5.42 (2026-11-06): the block spot is where real men stand with the ball STILL (lag not baked in).
// Re-locked G5.43 (2026-11-06): the support spot too (the side in possession, ball still).
// Re-locked G5.45 (2026-11-07): runs onto their line at the real rate (the ball not going forward).
// Re-locked G5.46 (2026-11-07): each man's depth for the possession (spell offset, DFL).
// Re-locked G5.47 (2026-11-07): the front man on their line, tracking it.
// Re-locked G5.49 (2026-11-07): the second man on their line too.
// Re-locked G5.50 (2026-11-07): line jobs close at 1 m/s with the ball not going forward.
// Re-locked G5.51 (2026-11-07): a ball in behind is played whatever the race read says.
// Re-locked G5.52 (2026-11-07): the block's depth for their possession.
// Re-locked G5.53 (2026-11-07): how many go into the box goes by their line's depth.
// Re-locked G5.54 (2026-11-07): the ball into an empty zone ahead (space, crosses).
// Re-locked G5.55 (2026-11-07): a ground ball into space only if ours gets there first.
// Re-locked G5.56 (2026-11-07): a man in their wide channel by their line's depth.
// Re-locked G5.57 (2026-11-07): the ball into space forward only, a die-at kick never softer than dying past its spot.
// Re-locked G5.60 (2026-11-08): box runners kept on a redraw, nearest spots, drawn from our pass's man.
// Re-locked G5.61 (2026-11-09): box count one roll per 3 s of the spell, deep hysteresis, runners in the box stay, held through our restarts.
// Re-locked G5.62 (2026-11-09): support men follow their line in as it drops below its usual depth.
// Re-locked G5.63 (2026-11-09): a busy front man (the pass's man, a runner) keeps the front job.
// Re-locked G5.68 (2026-11-09): the away side's formation turned 180° (y mirrored too).
// Re-locked G5.72 (2026-11-09): marking — CB/FB/DM goal-side of the man in their zone (§8.173).
// Re-locked G5.73 (2026-11-09): a pass goes high at the real share for its origin and length (§8.174).
// Re-locked G5.77 (2026-11-10): the footstep body (velocity only through a planted foot).
// Re-locked G5.79 (2026-11-10): kicks off a plant foot, strong / weak foot.
// Re-locked G5.80 (2026-11-10): the carrier chases his ball at its speed.
// Re-locked G5.84 (2026-11-10): a loft's angle by carry (real landing times).
// Re-locked G5.91 (2026-11-11): the ball in behind to the man already running (DFL lift by his speed).
// Re-locked G5.102 (2026-11-12): in-possession width by band.
// Re-locked G5.118 (2026-11-13): a supporting man's spot steps off a mate within 12 m (DFL SPACING).
// Re-locked G5.120 (2026-11-14): the slide by role and the ball's |y| (DFL ROLE WIDTH).
// Re-locked G5.121 (2026-11-14): in-possession width refit (DFL POSSESSION WIDTH).
// Re-locked G5.125 (2026-11-14): the ball wide 18-52 m out, the near DM/CM / AM / WIDE / ST supports the man on it (DFL WING MATES).
// Re-locked G5.127 (2026-11-15): leading a pass, the man on the ball keeps his carry (StatsBomb CARRY BY THIRD).
// Re-locked G5.128 (2026-11-16): a free carry's line drawn from real carries by zone (StatsBomb CARRY LINE).
// Re-locked G5.130 (2026-11-16): a pressed carry's line from real pressed carries (StatsBomb CARRY LINE).
// Re-locked G5.132 (2026-11-16): the carry line's zone + pressure latched for the spell (§8.233).
// Re-locked G5.133 (2026-11-16): a mate's pass weight by its length band (StatsBomb pass lengths, §8.236).
// Re-locked G5.135 (2026-11-16): the in-possession slide ramped to 0 at the centre line (§8.238).
// Re-locked G5.151 (2026-11-17): the man contesting their high ball attacks it from the launch, flat out (§8.256).
// Re-locked G5.154 (2026-11-18): loft landing times refit to every real flight past 1.8 m (DFL CHIP HEIGHT, §8.259).
// Re-locked G5.155 (2026-11-18): each loft at one of five real landing times for its carry (p10-p90, §8.260).
// Re-locked G5.156 (2026-11-18): an aimed loft carries backspin lift (C_L 0.25, DFL peak-for-time, §8.261).
// Re-locked G5.162 (2026-11-18): the block's depth from where the ball is, not where it's going (§8.267).
// Re-locked G5.168 (2026-11-18): a FB / DM-CM / WIDE holds his touchline a spell at the real share (DFL, §8.274).
// Re-locked G5.170 (2026-11-19): that share by the spell's age 0-3 / 3-8 / 8+ s (DFL, §8.276).
// Re-locked Law 8 (2026-12-05, mig 5380): kick-off positions + the referee's signal, the dropped ball's receiver.
constexpr std::uint64_t kGolden3v3   = 0x0956ab42d841204bULL;
// Re-locked G5.26 (2026-11-05, 11v11 only): runs into the box (DFL box occupancy).
// Re-locked G5.27 (2026-11-05): as the 3v3.
// Re-locked G5.28 (2026-11-05): as the 3v3.
// Re-locked G5.29 (2026-11-05): as the 3v3.
// Re-locked G5.30 (2026-11-06): as the 3v3.
// Re-locked G5.33 (2026-11-06): as the 3v3.
// Re-locked G5.37 (2026-11-06): shots go where real ones went; the keeper reacts to the strike.
// Re-locked G5.38 (2026-11-06): as the 3v3.
// Re-locked G5.39 (2026-11-06): as the 3v3.
// Re-locked G5.42 (2026-11-06): as the 3v3.
// Re-locked G5.43 (2026-11-06): as the 3v3.
// Re-locked G5.45 (2026-11-07): as the 3v3.
// Re-locked G5.46 (2026-11-07): as the 3v3.
// Re-locked G5.47 (2026-11-07): as the 3v3.
// Re-locked G5.49 (2026-11-07): as the 3v3.
// Re-locked G5.50 (2026-11-07): as the 3v3.
// Re-locked G5.51 (2026-11-07): as the 3v3.
// Re-locked G5.52 (2026-11-07): as the 3v3.
// Re-locked G5.53 (2026-11-07): as the 3v3.
// Re-locked G5.54 (2026-11-07): as the 3v3.
// Re-locked G5.55 (2026-11-07): as the 3v3.
// Re-locked G5.56 (2026-11-07): as the 3v3.
// Re-locked G5.57 (2026-11-07): as the 3v3.
// Re-locked G5.59 (2026-11-08, 11v11 only): the pass shares × the chooser's when-occupied kappa (DFL).
// Re-locked G5.60 (2026-11-08): as the 3v3.
// Re-locked G5.61 (2026-11-09): as the 3v3.
// Re-locked G5.62 (2026-11-09): as the 3v3.
// Re-locked G5.63 (2026-11-09): as the 3v3.
// Re-locked G5.68 (2026-11-09): as the 3v3.
// Re-locked G5.72 (2026-11-09): as the 3v3.
// Re-locked G5.73 (2026-11-09): as the 3v3.
// Re-locked G5.74 (2026-11-09): a zone's share split by distance; the 3v3 unchanged.
// Re-locked G5.75 (2026-11-09): high share by direction too; the 3v3 unchanged.
// Re-locked G5.76 (2026-11-10): our keeper out of the zone split, at his real share; the 3v3 unchanged.
// Re-locked G5.77 (2026-11-10): the footstep body.
// Re-locked G5.79 (2026-11-10): kicks off a plant foot.
// Re-locked G5.80 (2026-11-10): the carrier chases his ball at its speed.
// Re-locked G5.81 (2026-11-10): pressed, his carry's line from the real pressed first touches; the 3v3 unchanged.
// Re-locked G5.83 (2026-11-10): within his zone a marked man gets less of the share (DFL lift); the 3v3 unchanged.
// Re-locked G5.84 (2026-11-10): a loft's angle by carry (real landing times).
// Re-locked G5.91 (2026-11-11): the ball in behind to the man already running (DFL lift by his speed).
// Re-locked G5.102 (2026-11-12): in possession each pair stands the real width for the ball's band (DFL posswidth).
// Re-locked G5.118 (2026-11-13): a supporting man's spot steps off a mate within 12 m (DFL SPACING).
// Re-locked G5.120 (2026-11-14): the slide by role and the ball's |y|, a lone DM / AM / ST a side a spell (DFL ROLE WIDTH).
// Re-locked G5.121 (2026-11-14): in-possession width refit (DFL POSSESSION WIDTH).
// Re-locked G5.125 (2026-11-14): the ball wide 18-52 m out, the near DM/CM / AM / WIDE / ST supports the man on it (DFL WING MATES).
// Re-locked G5.127 (2026-11-15): leading a pass, the man on the ball keeps his carry (StatsBomb CARRY BY THIRD).
// Re-locked G5.128 (2026-11-16): a free carry's line drawn from real carries by zone (StatsBomb CARRY LINE).
// Re-locked G5.130 (2026-11-16): a pressed carry's line from real pressed carries (StatsBomb CARRY LINE).
// Re-locked G5.132 (2026-11-16): the carry line's zone + pressure latched for the spell (§8.233).
// Re-locked G5.133 (2026-11-16): a mate's pass weight by its length band (StatsBomb pass lengths, §8.236).
// Re-locked G5.135 (2026-11-16): the in-possession slide ramped to 0 at the centre line (§8.238).
// Re-locked G5.144 (2026-11-17): the keeper goes long at the real share, goal kicks and open play (StatsBomb, §8.248).
// Re-locked G5.151 (2026-11-17): as the 3v3.
// Re-locked G5.154 (2026-11-18): as the 3v3.
// Re-locked G5.155 (2026-11-18): as the 3v3.
// Re-locked G5.156 (2026-11-18): as the 3v3.
// Re-locked G5.157 (2026-11-18): the pass split's marker lift by Height, flat and high apart (DFL, §8.262); 3v3 unchanged.
// Re-locked G5.161 (2026-11-18): a ball in behind's mode at the real share, the read only its risk (§8.266); 3v3 unchanged.
// Re-locked G5.162 (2026-11-18): as the 3v3.
// Re-locked G5.168 (2026-11-18): as the 3v3.
// Re-locked G5.170 (2026-11-19): as the 3v3.
// Re-locked G5.171 (2026-11-19): a man who went to his touchline keeps it the spell, not into their last 35 m (§8.277); 3v3 unchanged.
// Re-locked G5.172 (2026-11-19): a wide zone's two wings apart in the pass policy, the far one at its real share (§8.278); 3v3 unchanged.
// Re-locked Law 8 (2026-12-05, mig 5380): as the 3v3.
constexpr std::uint64_t kGolden11v11 = 0xe0a14fdb3ed46ac9ULL;

struct Rig {
    World world;
    ai::Brain brain;
    ai::TeamSetup setup;

    explicit Rig(std::uint8_t n, ai::FormationSpec spec = {})
        : world{n, Fixed64::fromInt(6), kHX, kHY},
          brain{ai::TeamSetup::splitHalves(n), kHX, kHY, spec, spec},
          setup{ai::TeamSetup::splitHalves(n)} {
        const std::uint8_t per = n / 2;
        for (std::uint8_t i = 0; i < n; ++i) {
            const bool home = i < per;
            const std::uint8_t k = home ? i : i - per;
            const Fixed64 y = per > 1
                ? Fixed64::fromInt(-25) + Fixed64::fromInt(50) *
                      Fixed64::fromFraction(k, per - 1)
                : Fixed64::zero();
            world.placePlayer(i, Vec3{Fixed64::fromInt(home ? -15 : 15), y,
                                      Fixed64::zero()},
                              Vec2{home ? Fixed64::one() : -Fixed64::one(),
                                   Fixed64::zero()});
            world.setTeam(i, home ? 0 : 1);
            world.setKeeper(i, ai::builtinFormation(per).positions[k].keeper);
        }
    }

    int run(int ticks) {
        int goals = 0;
        for (int t = 0; t < ticks; ++t) {
            for (std::uint8_t s = 0; s < world.playerCount(); ++s) {
                const ai::Orders o = brain.ordersFor(s, world);
                world.setIntent(s, o.move);
                if (o.action != core::Action::None)
                    world.setAction(s, o.action, o.carry_m);
            }
            for (const core::MatchEvent& e : world.tick())
                if (e.type == core::MatchEventType::Goal) ++goals;
        }
        return goals;
    }
};

}  // namespace

FH_TEST(formation_anchors_stay_on_pitch) {
    for (std::uint8_t n : {3, 5, 8, 11}) {
        const auto bases = ai::formationBases(n);
        FH_EXPECT_EQ(bases.size(), n);
        // Worst-case ball positions must never push an anchor off-pitch.
        for (const Vec3 ball : {Vec3{kHX, kHY, Fixed64::zero()},
                                Vec3{-kHX, -kHY, Fixed64::zero()}}) {
            for (std::size_t i = 0; i < bases.size(); ++i) {
                for (int sign : {+1, -1}) {
                    const Vec2 a = ai::anchorFor(bases[i], sign, ball, kHX,
                                                 kHY, n >= 5 && i == 0);
                    FH_EXPECT(math::fx_abs(a.x) <= kHX);
                    FH_EXPECT(math::fx_abs(a.y) <= kHY);
                }
            }
        }
    }
}

FH_TEST(brain_is_pure_same_world_same_orders) {
    Rig r{11 * 2};
    r.run(50);
    const auto a = r.brain.ordersFor(7, r.world);
    const auto b = r.brain.ordersFor(7, r.world);
    FH_EXPECT_EQ(a.move.move.x.raw, b.move.move.x.raw);
    FH_EXPECT_EQ(a.move.move.y.raw, b.move.move.y.raw);
    FH_EXPECT(a.action == b.action);
}

FH_TEST(players_clamped_to_pitch_apron) {
    // Drive one player hard at a corner for 30 seconds.
    World w{1, Fixed64::fromInt(6), kHX, kHY};
    core::MoveIntent m;
    m.move = Vec2{Fixed64::one(), Fixed64::one()};
    for (int i = 0; i < 900; ++i) {
        w.setIntent(0, m);
        w.tick();
    }
    FH_EXPECT(w.player(0).pos.x <= kHX + Fixed64::fromInt(2));
    FH_EXPECT(w.player(0).pos.y <= kHY + Fixed64::fromInt(2));
}

FH_TEST(ai_match_flows_possession_and_stays_on_pitch) {
    Rig r{22};
    r.run(30 * 60 * 3 - 90);  // 3 sim-minutes, the last 3 seconds checked tick by tick
    // Somebody must be with the ball — within 10 m at some tick of the last
    // 3 seconds (one instant can catch a pass rolling between two men, or a
    // long ball landing in space with the keeper still 10 m off it, G5.25).
    bool someone_near_ball = false;
    for (int t = 0; t < 90; ++t) {
        r.run(1);
        for (std::uint8_t i = 0; i < 22; ++i) {
            const auto& p = r.world.player(i);
            FH_EXPECT(math::fx_abs(p.pos.x) <= kHX + Fixed64::fromInt(2));
            FH_EXPECT(math::fx_abs(p.pos.y) <= kHY + Fixed64::fromInt(2));
            const Vec2 d{p.pos.x - r.world.ball().pos.x,
                         p.pos.y - r.world.ball().pos.y};
            if (math::lengthSquared(d) < Fixed64::fromInt(100))
                someone_near_ball = true;
        }
        // G5.128: a dead ball waiting on its taker (a corner's flag is 20 m+ from everyone
        // while he walks over) is the game going on too.
        if (r.world.restartTeam() != 0xFF) someone_near_ball = true;
        // G5.154 (§8.259): so is a ball in the air — the window caught a keeper's punt, 15 m up,
        // landing 28 m from everyone (real long kicks land in space too).
        if (r.world.ball().pos.z > Fixed64::fromInt(2)) someone_near_ball = true;
    }
    FH_EXPECT(someone_near_ball);
}

FH_TEST(steal_contest_transfers_carried_ball) {
    World w{2, Fixed64::fromInt(6), kHX, kHY};
    w.setTeam(0, 0);
    w.setTeam(1, 1);
    // Slot 0 captures at centre; slot 1 parks touch-tight on the carry spot.
    w.placePlayer(0, Vec3{Fixed64::fromFraction(-3, 10), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{Fixed64::one(), {}});
    w.placePlayer(1, Vec3{Fixed64::fromFraction(5, 10), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{-Fixed64::one(), {}});
    w.giveBall(1); w.placeBall(core::BallState{});   // open play, the ball free (not a kick-off: Law 8.1)
    w.tick();  // slot 0 captures (nearer)
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT_EQ(*w.ball().owner, 0);
    // Stand still: the carried ball sits 0.4 ahead of slot 0 — inside
    // slot 1's steal radius. kStealTicks later it changes hands.
    for (int i = 0; i <= core::kStealTicks + 1; ++i) w.tick();
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT_EQ(*w.ball().owner, 1);
}

FH_TEST(teammate_never_steals) {
    World w{2, Fixed64::fromInt(6), kHX, kHY};
    w.setTeam(0, 0);
    w.setTeam(1, 0);  // same team
    w.placePlayer(0, Vec3{Fixed64::fromFraction(-3, 10), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{Fixed64::one(), {}});
    w.placePlayer(1, Vec3{Fixed64::fromFraction(5, 10), Fixed64::zero(),
                          Fixed64::zero()}, Vec2{-Fixed64::one(), {}});
    w.giveBall(1); w.placeBall(core::BallState{});   // open play, the ball free (not a kick-off: Law 8.1)
    for (int i = 0; i < core::kStealTicks * 3; ++i) w.tick();
    FH_EXPECT(w.ball().owner.has_value());
    FH_EXPECT_EQ(*w.ball().owner, 0);
}

// Tactics trainer step 1: a man carries a label only while his side's phase is a
// defending one (block, transition to defend, their set piece) and never in goal; the
// label follows the engine, so a side that has just won it keeps it until its phase
// flips. At most one presser a side.
FH_TEST(trainer_labels_out_of_possession) {
    Rig r{22};
    int labelled = 0, press_frames = 0;
    for (int t = 0; t < 1500; ++t) {
        r.run(1);
        int press[2] = {0, 0};
        for (std::uint8_t s = 0; s < r.world.playerCount(); ++s) {
            const ai::Act a = r.brain.actOf(s, r.world, r.brain.ordersFor(s, r.world));
            if (a == ai::Act::None) continue;
            const std::uint8_t tm = r.world.player(s).team;
            const ai::Phase ph = r.brain.phaseOf(tm);
            FH_EXPECT(!r.world.isKeeper(s));
            FH_EXPECT(ph == ai::Phase::DefendingBlock || ph == ai::Phase::DefensiveTransition || ph == ai::Phase::TheirSetPiece);
            ++labelled;
            if (a == ai::Act::PressBall) ++press[tm & 1];
        }
        FH_EXPECT(press[0] <= 1 && press[1] <= 1);
        press_frames += press[0] + press[1];
    }
    FH_EXPECT(labelled > 0);
    FH_EXPECT(press_frames > 0);
}

FH_TEST(ai_goldens_3v3_and_11v11) {
    // Standing slot-count-agnosticism goldens: 2000 ticks of pure AI play.
    // Re-lock ONLY with a slice that deliberately changes behavior.
    auto hash_for = [](std::uint8_t n) {
        Rig r{n};
        r.run(2000);
        return core::canonicalHash(r.world);
    };
    const auto h3 = hash_for(6);    // 3v3
    const auto h11 = hash_for(22);  // 11v11
    FH_EXPECT_EQ(h3, hash_for(6));
    FH_EXPECT_EQ(h11, hash_for(22));
    std::printf("3v3 golden:  0x%016llx\n11v11 golden: 0x%016llx\n",
                static_cast<unsigned long long>(h3),
                static_cast<unsigned long long>(h11));
    // Locked 2026-10-21 with slice G2.6:
    FH_EXPECT_EQ(h3, kGolden3v3);
    FH_EXPECT_EQ(h11, kGolden11v11);
}

// G5.73 (§8.174): the real high share by the passer's metres off his own goal and the pass's
// length — the table at the band middles, linear between, held past the ends; 0 in [0][0] = off.
FH_TEST(pass_high_share_by_origin_and_length) {
    ai::PossessionParams P;
    P.configure(core::ModelParams{});
    auto pm = [](Fixed64 x) { return static_cast<int>((x * Fixed64::fromInt(1000)).raw >> Fixed64::FRAC_BITS); };
    FH_EXPECT(P.high_on);
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(20), Fixed64::fromInt(3))) - 55) <= 1);    // own third, short
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(20), Fixed64::fromInt(35))) - 539) <= 1);  // a band middle
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(50), Fixed64::fromInt(40))) - 597) <= 1);  // 419 .. 775 halfway
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(80), Fixed64::fromInt(70))) - 874) <= 1);  // held past 55 m
    core::ModelParams off; off.setMilli("physics.pass.high_0_0", 0);
    ai::PossessionParams Q; Q.configure(off);
    FH_EXPECT(!Q.high_on);
}

FH_TEST(pass_pick_lambda_by_origin) {
    // G5.74 (§8.175): a zone's share split among its mates by e^(-d/lambda), DFL fit 15 / 10 / 8 m;
    // 0 = the old even split.
    ai::PossessionParams P;
    P.configure(core::ModelParams{});
    FH_EXPECT_EQ(P.pick_lambda[0].raw, Fixed64::fromInt(15).raw);
    FH_EXPECT_EQ(P.pick_lambda[1].raw, Fixed64::fromInt(10).raw);
    FH_EXPECT_EQ(P.pick_lambda[2].raw, Fixed64::fromInt(8).raw);
    // A wide man's two wide mates, 12 m and 52 m off: the near flank takes nearly all of it.
    const Fixed64 n = math::fx_exp_neg(Fixed64::fromInt(12) / P.pick_lambda[0]);
    const Fixed64 f = math::fx_exp_neg(Fixed64::fromInt(52) / P.pick_lambda[0]);
    FH_EXPECT(n / (n + f) > Fixed64::fromFraction(9, 10));
    core::ModelParams off; off.setMilli("physics.pass.pick_lambda_1", 0);
    ai::PossessionParams Q; Q.configure(off);
    FH_EXPECT_EQ(Q.pick_lambda[1].raw, 0);
}

FH_TEST(pass_pick_marked_lift) {
    // G5.83 (§8.184): within his zone a man's share x the DFL lift by his nearest opponent's metres
    // (8+ m = 1; inside 2 m a quarter in every third); mark_on 0 = the distance split alone.
    ai::PossessionParams P;
    P.configure(core::ModelParams{});
    FH_EXPECT(P.mark_on);
    for (int b = 0; b < 3; ++b) {
        FH_EXPECT_EQ(P.mark_lift[b][4].raw, Fixed64::one().raw);
        FH_EXPECT(P.mark_lift[b][0] < Fixed64::fromFraction(3, 10));
        FH_EXPECT(P.mark_lift[b][3] > P.mark_lift[b][2] && P.mark_lift[b][3] < Fixed64::fromFraction(1, 2));
    }
    core::ModelParams off; off.setMilli("physics.pass.mark_on", 0);
    ai::PossessionParams Q; Q.configure(off);
    FH_EXPECT(!Q.mark_on);
    // G5.157 (§8.262): a high pass has its own lift (DFL Height high): a marked man keeps half or more of
    // a free one's share in midfield; mark_hi_on 0 = both modes on G5.83's all-pass table.
    FH_EXPECT(P.mark_hi_on);
    for (int q = 0; q < 4; ++q) FH_EXPECT(P.mark_lift_hi[1][q] > P.mark_lift[1][q]);
    FH_EXPECT(P.mark_lift_hi[1][0] > Fixed64::fromFraction(1, 2));
    core::ModelParams one; one.setMilli("physics.pass.mark_hi_on", 0);
    ai::PossessionParams R; R.configure(one);
    FH_EXPECT(!R.mark_hi_on);
    FH_EXPECT_EQ(R.mark_lift[1][0].raw, Fixed64::fromFraction(27, 100).raw);
}

FH_TEST(pass_high_share_by_direction) {
    // G5.75 (§8.176): StatsBomb PL 15/16 — a 35 m pass from our third goes high 73% forward,
    // 12% across, 4% back; high_dir_on 0 (or no direction) = the length-only table.
    ai::PossessionParams P;
    P.configure(core::ModelParams{});
    auto pm = [](Fixed64 v) { return static_cast<int>((v * Fixed64::fromInt(1000)).raw >> Fixed64::FRAC_BITS); };
    FH_EXPECT(P.high_dir_on);
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(20), Fixed64::fromInt(35), 0)) - 729) <= 1);
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(20), Fixed64::fromInt(35), 1)) - 122) <= 1);
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(20), Fixed64::fromInt(35), 2)) - 44) <= 1);
    FH_EXPECT(std::abs(pm(P.highShare(Fixed64::fromInt(20), Fixed64::fromInt(35))) - 539) <= 1);
    core::ModelParams off; off.setMilli("physics.pass.high_dir_on", 0);
    ai::PossessionParams Q; Q.configure(off);
    FH_EXPECT(std::abs(pm(Q.highShare(Fixed64::fromInt(20), Fixed64::fromInt(35), 1)) - 539) <= 1);
}

FH_TEST(pass_to_own_keeper_share) {
    // G5.76 (§8.177): StatsBomb PL 15/16 — the share of an outfielder's passes to his own keeper,
    // by the passer's 10 m off his own goal: 12% from 10-20 m, 1.5% from 40-50, ~0 past halfway.
    // gk_on 0 = the keeper back in the zone split.
    ai::PossessionParams P;
    P.configure(core::ModelParams{});
    auto pm = [](Fixed64 v) { return static_cast<int>((v * Fixed64::fromInt(10000)).raw >> Fixed64::FRAC_BITS); };
    FH_EXPECT(P.gk_on);
    FH_EXPECT(std::abs(pm(P.gk_share[1]) - 1207) <= 1);
    FH_EXPECT(std::abs(pm(P.gk_share[4]) - 154) <= 1);
    FH_EXPECT(pm(P.gk_share[7]) <= 3);
    core::ModelParams off; off.setMilli("physics.pass.gk_on", 0);
    ai::PossessionParams Q; Q.configure(off);
    FH_EXPECT(!Q.gk_on);
}

FH_TEST_MAIN()

// Slice 3 (ai/Pieces.hpp, docs/game-brains.md §10b): everyone starts holding today's engine — Press, DoubleTeam, Marking in
// that order — and a man who does not hold Marking never marks: out of possession he holds his block spot instead, while
// the men who hold it still mark.
FH_TEST(pieces_marking_held_or_not) {
    const ai::PieceBook d = ai::PieceBook::engineDefault();
    FH_EXPECT_EQ(d.size(), 3);
    FH_EXPECT(d.at(0).piece == ai::pieces::press());
    FH_EXPECT(d.at(1).piece == ai::pieces::doubleTeam());
    FH_EXPECT(d.at(2).piece == ai::pieces::marking());
    Rig base{22};
    for (std::uint8_t s = 0; s < 22; ++s) FH_EXPECT(base.brain.piecesOf(s).holds(ai::pieces::marking()));
    // Which outfielder marks most in a plain run: he is the one we coach it out of.
    int marks[22] = {};
    for (int t = 0; t < 1500; ++t) {
        base.run(1);
        for (std::uint8_t s = 0; s < 22; ++s) marks[s] += base.brain.stateOf(s) == ai::DefendingBlock::markMan();
    }
    std::uint8_t k = 0;
    for (std::uint8_t s = 1; s < 22; ++s) if (marks[s] > marks[k]) k = s;
    FH_EXPECT(marks[k] > 0);
    Rig r{22};
    ai::PieceBook b = ai::PieceBook::engineDefault();
    FH_EXPECT(b.drop(ai::pieces::marking()));
    FH_EXPECT(!b.holds(ai::pieces::marking()));
    r.brain.setPieces(k, b);
    int his = 0, others = 0;
    for (int t = 0; t < 1500; ++t) {
        r.run(1);
        for (std::uint8_t s = 0; s < 22; ++s) {
            const bool m = r.brain.stateOf(s) == ai::DefendingBlock::markMan();
            (s == k ? his : others) += m;
        }
    }
    FH_EXPECT_EQ(his, 0);
    FH_EXPECT(others > 0);
}

// Slice 3's test of the seam (docs/game-brains.md §10c): any one slot driven by recorded orders — his brain's decisions
// played back as plain Intents, his brain not asked — and the other 21 still play the same match, bit-exact. No brain may
// read another brain's decision state; a human holding the slot is the same case.
FH_TEST(seam_one_slot_from_recorded_intents_replays_bit_exact) {
    constexpr int kTicks = 1500;
    for (std::uint8_t k : {std::uint8_t{3}, std::uint8_t{16}}) {
        Rig a{22};
        std::vector<ai::Orders> rec;
        rec.reserve(kTicks);
        for (int t = 0; t < kTicks; ++t) {
            for (std::uint8_t s = 0; s < 22; ++s) {
                const ai::Orders o = a.brain.ordersFor(s, a.world);
                if (s == k) rec.push_back(o);
                a.world.setIntent(s, o.move);
                if (o.action != core::Action::None) a.world.setAction(s, o.action, o.carry_m);
            }
            a.world.tick();
        }
        Rig b{22};
        for (int t = 0; t < kTicks; ++t) {
            for (std::uint8_t s = 0; s < 22; ++s) {
                const ai::Orders o = s == k ? rec[static_cast<std::size_t>(t)] : b.brain.ordersFor(s, b.world);
                b.world.setIntent(s, o.move);
                if (o.action != core::Action::None) b.world.setAction(s, o.action, o.carry_m);
            }
            b.world.tick();
        }
        FH_EXPECT_EQ(core::canonicalHash(a.world), core::canonicalHash(b.world));
    }
}

// Slice 3: the book comes from rows — pieces.t<team>.slot<k>.missing_<concept> (game_team_missing_pieces: a
// game_player_pieces row with mastery 0, or a belief that neglects it). Zonal marking (189) missing for one man takes
// Marking out of his book; everyone else keeps today's engine.
FH_TEST(pieces_book_from_missing_rows) {
    Rig r{22};
    const std::uint8_t k = 16;   // away slot 5 → pieces.t1.slot5
    core::ModelParams mp;
    mp.setMilli("pieces.t1.slot5.missing_189", 1000);
    r.brain.setModelParams(mp);
    FH_EXPECT(!r.brain.piecesOf(k).holds(ai::pieces::marking()));
    FH_EXPECT(r.brain.piecesOf(k).holds(ai::pieces::press()));
    for (std::uint8_t s = 0; s < 22; ++s)
        if (s != k) FH_EXPECT(r.brain.piecesOf(s).holds(ai::pieces::marking()));
    int his = 0;
    for (int t = 0; t < 1500; ++t) {
        r.run(1);
        his += r.brain.stateOf(k) == ai::DefendingBlock::markMan();
    }
    FH_EXPECT_EQ(his, 0);
}

