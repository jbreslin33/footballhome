// game/src/core/World.cpp

#include "core/World.hpp"
#include "taxonomy/Behaviour.hpp"

namespace fh::game::core {

using math::Fixed64;
using math::Vec2;
using math::Vec3;

World::World(SlotIndex player_count, Fixed64 max_speed,
             const Pitch& pitch, std::uint32_t half_length_ticks)
    : players_(player_count),
      intents_(player_count),
      actions_(player_count, Action::None),
      carry_m_(player_count, 0),
      aim_(player_count),
      has_aim_(player_count, 0),
      aim_z_(player_count),
      first_time_(player_count, 0),
      die_(player_count, 0),
      tq_scale_(player_count, 1000),
      pass_to_(player_count, 0xFF),
      bodies_(player_count),
      feet_(player_count),
      keeper_(player_count, false),
      pitch_{pitch},
      half_x_{pitch.halfX()},
      half_y_{pitch.halfY()},
      half_length_ticks_{half_length_ticks} {
    for (auto& p : players_) p.max_speed = max_speed;
    skill_.assign(player_count, PlayerSkill::perfect());   // the server sets the real numbers
    cautions_.assign(player_count, 0); sent_off_.assign(player_count, false);   // Law 12.4
    for (int i = 0; i < kOfficialCount; ++i)
        officials_.setOfficial(static_cast<OfficialRole>(i), OfficialRatings{}, Body{}, max_speed);
    officials_.place(half_x_, half_y_);
    // The opening kickoff belongs to home; the ball starts dead on the
    // spot so an away player can't poach it before "the whistle".
    restart_team_ = 0;
    assignFeet();
}

// G5.79 (§8.180): each man's strong foot — left 24.1% of PL 15/16 outfielders — and his weak-foot habit,
// the share of his footed passes off his weaker foot, drawn from the real spread over players
// (p10 .051, p25 .089, med .127, p75 .173, p90 .242; benchmarks_statsbomb_foot.py). By slot and match
// seed until the roster carries real feet.
void World::assignFeet() {
    const std::size_t n = players_.size();
    strong_.assign(n, 0); kick_foot_.assign(n, 0); kick_kind_.assign(n, 0); weakp_.assign(n, Fixed64::fromFraction(127, 1000));
    static const int kQ[7][2] = {{0, 20}, {100, 51}, {250, 89}, {500, 127}, {750, 173}, {900, 242}, {1000, 400}};   // (quantile, share) permille
    for (SlotIndex i = 0; i < n; ++i) {
        const Fixed64 u1 = (detNoise(match_seed_, 0, i, 50) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        const Fixed64 u2 = (detNoise(match_seed_, 0, i, 51) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        strong_[i] = u1 < Fixed64::fromFraction(241, 1000) ? 1 : 0;
        kick_foot_[i] = strong_[i];
        for (int q = 1; q < 7; ++q) {
            const Fixed64 a = Fixed64::fromFraction(kQ[q - 1][0], 1000), b = Fixed64::fromFraction(kQ[q][0], 1000);
            if (u2 <= b || q == 6) {
                const Fixed64 f = (u2 - a) / (b - a);
                weakp_[i] = Fixed64::fromFraction(kQ[q - 1][1], 1000) + (Fixed64::fromFraction(kQ[q][1], 1000) - Fixed64::fromFraction(kQ[q - 1][1], 1000)) * f;
                break;
            }
        }
    }
}

// The foot for this kick: his weak one at his own habit's rate, else his strong one.
std::uint8_t World::chooseFoot(SlotIndex s) const {
    if (s >= strong_.size()) return 0;
    const Fixed64 u = (detNoise(match_seed_, clock_.tick(), s, 52) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    return u < weakp_[s] ? static_cast<std::uint8_t>(1 - strong_[s]) : strong_[s];
}

void World::configureKicks(const ModelParams& p) {
    arrive_short_ = p.fixed("physics.pass.arrive_short", 9000);   // G5.232 (§8.338)
    arrive_full_m_ = p.fixed("physics.pass.arrive_full_m", 15000);
    arrive_x_ = p.fixed("physics.pass.arrive_x", 1000);   // R3 lever test (11/30): does a pass's weight decide it? harness only
    kicks_on_ = p.fixed("physics.kick.plant_on", 1000).raw > 0;
    kick_reach_ = p.fixed("physics.kick.reach_m", 1000);
    weak_deg_ = p.fixed("physics.kick.weak_deg", 3000);
    kick_wait_max_ = p.integer("physics.kick.wait_ms", 500) * kTickRate / 1000;
    first_touch_on_ = p.fixed("physics.first_touch.on", 0).raw > 0;   // OFF: §8.181 — the receiver's wish at the touch is still "go to the ball"
    touch_defer_ = p.fixed("physics.first_touch.defer", 1000).raw > 0;   // G5.81 (§8.182)
    touch_body_ = p.fixed("physics.first_touch.body", 1000).raw > 0;     // G5.81 (§8.182)
}

void World::setIntent(SlotIndex slot, const MoveIntent& intent) {
    if (slot >= intents_.size()) return;  // unknown slot: drop, never throw
    intents_[slot] = intent;
}

void World::setAction(SlotIndex slot, Action action, std::uint8_t carry_m,
                      std::uint8_t pass_to, bool first_time, const Vec2* aim, Fixed64 aim_z, bool die, std::uint16_t tq_scale_milli) {
    if (slot >= actions_.size()) return;
    if (action == Action::None) return;  // only non-None latches
    actions_[slot] = action;
    carry_m_[slot] = carry_m;
    first_time_[slot] = first_time ? 1 : 0;
    die_[slot] = die ? 1 : 0;
    tq_scale_[slot] = tq_scale_milli;
    pass_to_[slot] = pass_to;
    has_aim_[slot] = aim ? 1 : 0;
    if (aim) aim_[slot] = *aim;
    aim_z_[slot] = aim_z;
}

void World::placePlayer(SlotIndex slot, const Vec3& pos, const Vec2& face) {
    if (slot >= players_.size()) return;
    players_[slot].pos = pos;
    players_[slot].vel = Vec3{};  // placed standing (G4.51: speed is state)
    players_[slot].dive_ticks = 0;
    players_[slot].recovery_ticks = 0;   // a coach's restart: everyone on his feet
    players_[slot].recovery_kind = 0;
    players_[slot].face = face;
}

void World::setTeam(SlotIndex slot, std::uint8_t team) {
    if (slot >= players_.size()) return;
    players_[slot].team = team;
}

void World::setKeeper(SlotIndex slot, bool keeper) {
    if (slot >= keeper_.size()) return;
    keeper_[slot] = keeper;
    keeper_at_start_ = keeper_;   // Law 12.4: the named keepers, back for the next match after a keeper is sent off
}

void World::tickPlayers() {
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        if (sent_off_[i]) { players_[i].vel = Vec3{}; continue; }   // Law 12.4: he has left the field
        PlayerState& p = players_[i];
        // Tackle recovery: sprawled on the turf — no movement this tick.
        if (p.recovery_ticks > 0) {
            if (--p.recovery_ticks == 0) p.recovery_kind = 0;
            p.vel = Vec3{};
            continue;
        }
        Vec2 desire = intents_[i].move;
        const bool cdg = ball_.owner && *ball_.owner == i && !keeper_[i] && !heldRestart() && restart_team_ == 0xFF && clock_.tick() > owned_at_tick_ + 30;
        Fixed64 cd_wish = math::length(desire), cd_after = Fixed64::zero(); bool cd_chase = false;
        // G5.4: holding it he takes it along, he doesn't run at goal. A real
        // carry is ~5 m and gains 2-3 m (PL 2015/16). Off without carry_share.
        if (carry_share_.raw > 0 && ball_.owner && *ball_.owner == i && clock_.tick() < hold_until_tick_) {
            const Fixed64 cs = carryShare(i);
            desire = Vec2{desire.x * cs, desire.y * cs};
        }
        if (math::lengthSquared(desire) > Fixed64::one()) {
            desire = desire.normalized();  // hostile overlong vector buys nothing
        }
        // G5.263 (§8.369): a stoppage is walked, not sprinted — while a restart is held a man
        // goes to his spot at physics.dead.pace_mps at most. DFL (benchmarks_tracking_deadmove.py): real players are still
        // moving when the throw is taken (last 5 s mean 1.10 m/s, 48% at 1 m/s+; 11-20 s after the ball went dead 0.9-1.2);
        // ours ran there at 2-2.7 m/s in the first 6 s and stood (0.1-0.3 by 11-20 s, ~0 by 21-30). No row = 0, off.
        if (dead_pace_.raw > 0 && restart_team_ != 0xFF && p.max_speed.raw > 0) {
            FH_BEHAVIOUR(dead_ball_walk);
            const Fixed64 cap = dead_pace_ / p.max_speed, m = math::length(desire);
            if (m > cap) desire = Vec2{desire.x * cap / m, desire.y * cap / m};
        }
        cd_after = math::length(desire);
        // G5.78 (§8.179): a carrier whose rolling ball is out of his reach goes to it — the
        // body keeps the ball (the brain still thinks it is at his feet). The ball first (3:1
        // over his wish, which can point straight away from it), at least a jog's share.
        if (dribble_on_ && ball_.owner && *ball_.owner == i && !keeper_[i] && !heldRestart()) {
            const Vec2 tb{ball_.pos.x - p.pos.x, ball_.pos.y - p.pos.y};
            const Fixed64 db2 = math::lengthSquared(tb);
            if (db2 > Fixed64::fromFraction(81, 100)) {
                const Vec2 u = math::normalized(tb);
                Fixed64 m = math::length(desire);
                if (m < Fixed64::fromFraction(3, 5)) m = Fixed64::fromFraction(3, 5);
                // ...and at least as fast as the ball is rolling (his hold can't leave it behind)
                const Fixed64 tp = p.max_speed * bodies_[i].dribble();
                if (tp.raw > 0) {
                    Fixed64 need = math::length(Vec2{ball_.vel.x, ball_.vel.y}) / tp + Fixed64::fromFraction(15, 100);
                    if (need > Fixed64::one()) need = Fixed64::one();
                    if (m < need) m = need;
                }
                const Vec2 w = math::lengthSquared(desire) > Fixed64::fromFraction(1, 100) ? math::normalized(desire) : u;
                desire = math::normalized(Vec2{w.x + u.x * Fixed64::fromInt(3), w.y + u.y * Fixed64::fromInt(3)});   // the ball first
                desire = Vec2{desire.x * m, desire.y * m};
                cd_chase = true;
            }
        }
        // G5.2: the man taking a throw, goal kick or corner stands on his
        // spot until he's played it; the move is only his aim.
        if (heldRestart() && ball_.owner && *ball_.owner == i) {
            if (intents_[i].face.x.raw == 0 && intents_[i].face.y.raw == 0 &&
                (desire.x.raw != 0 || desire.y.raw != 0))
                p.face = math::normalized(desire);
            desire = Vec2{};
        }
        // Locomotion (G4.51): velocity relaxes toward the wanted one
        // (Locomotion.hpp) — no more 0 → top speed in a tick, no free
        // reversals. A carrier's top speed is the dribble share of his own.
        const Body& body = bodies_[i];
        const Fixed64 top = (ball_.owner && *ball_.owner == i) ? p.max_speed * body.dribble()
                                                               : p.max_speed;
        // In the air from a dive he goes where he launched (G4.51).
        const bool flying = p.dive_ticks > 0;
        // Facing (G4.53): his body turns toward where he wants to face —
        // the intent's face, else the way he's trying to go — at his own
        // yaw rate; moving off that line costs speed (Body::gait).
        if (!flying) {
            Vec2 want = intents_[i].face;
            if (want.x.raw == 0 && want.y.raw == 0) want = desire;
            if (want.x.raw != 0 || want.y.raw != 0)
                p.face = body.turnToward(p.face, math::normalized(want), kTickDt);
        }
        Fixed64 share = Fixed64::one();
        if (desire.x.raw != 0 || desire.y.raw != 0)
            share = body.gait(p.face, math::normalized(desire));
        Vec2 v;
        const Vec2 v0{p.vel.x, p.vel.y};
        const Vec2 vw{desire.x * top * share, desire.y * top * share};
        if (flying) {
            v = v0;
            feet_[i].down[0] = feet_[i].down[1] = false;
        } else if (steps_.on()) {
            // G5.77 (§8.178): his feet decide. The law's push at this speed's caps, delivered only
            // while a foot is down, at 1/cf of the stride-average so the stride adds up the same.
            const Fixed64 s0 = math::length(v0);
            const Vec2 a = body.accel(v0, vw, steps_.accCap(s0), steps_.brkCap(s0), steps_.latCap(s0));
            const Footsteps::Timing tm = Footsteps::timing(s0);
            const Vec2 ac{a.x / tm.cf, a.y / tm.cf};
            const bool moving = s0 > Fixed64::fromFraction(1, 4) || math::lengthSquared(vw) > Fixed64::fromFraction(1, 16);
            const bool contact = steps_.advance(feet_[i], Vec2{p.pos.x, p.pos.y}, v0, ac, p.face, moving, kTickDt);
            v = contact ? Vec2{v0.x + ac.x * kTickDt, v0.y + ac.y * kTickDt} : v0;
        } else {
            v = body.step(v0, vw, kTickDt);
        }
        if (cdg) {
            auto& D = carry_diag_; ++D.n; if (cd_chase) ++D.chase; if (cd_wish > Fixed64::fromFraction(99, 100)) ++D.wfull;
            D.wish += cd_wish; D.after += cd_after; D.desire += math::length(desire); D.gait += share;
            D.top += top; D.vw += math::length(vw); D.v0 += math::length(v0); D.v1 += math::length(v);
            if (math::lengthSquared(v0) > Fixed64::fromFraction(1, 100) && math::lengthSquared(desire) > Fixed64::fromFraction(1, 100)) {
                const Vec2 a = math::normalized(v0), b = math::normalized(desire); D.ang += a.x * b.x + a.y * b.y; ++D.contact; }
            ++D.vb[std::min<std::int64_t>(7, math::length(v).raw >> Fixed64::FRAC_BITS)]; ++D.vwb[std::min<std::int64_t>(7, math::length(vw).raw >> Fixed64::FRAC_BITS)];
        }
        p.vel = Vec3{v.x, v.y, Fixed64::zero()};
        p.pos += p.vel * kTickDt;
        // Pitch bounds (+2 m apron): G1's live test watched a scorer chase
        // the ball clean off the grass. Hard clamp, no bounce — players
        // aren't balls.
        const Fixed64 margin = Fixed64::fromInt(2);
        // The wall also stops him (G4.51): no speed kept into it.
        if (p.pos.x > half_x_ + margin) { p.pos.x = half_x_ + margin; p.vel.x = Fixed64::zero(); }
        if (p.pos.x < -half_x_ - margin) { p.pos.x = -half_x_ - margin; p.vel.x = Fixed64::zero(); }
        if (p.pos.y > half_y_ + margin) { p.pos.y = half_y_ + margin; p.vel.y = Fixed64::zero(); }
        if (p.pos.y < -half_y_ - margin) { p.pos.y = -half_y_ - margin; p.vel.y = Fixed64::zero(); }
        if (flying && --p.dive_ticks == 0) {  // lands: down on the turf
            p.vel = Vec3{};
            p.recovery_ticks = loco_.diveGroundTicks();
            p.recovery_kind = 3;
        }
        // In the air from a dive he faces where he flies.
        if (flying && math::lengthSquared(v) >= Fixed64::fromFraction(1, 4))
            p.face = math::normalized(v);
    }

    // Player-player collisions [v1 Slice 27]: circle-circle overlap is
    // resolved by pushing both bodies apart equally along the centre
    // axis (equal mass until body attributes land). One pass suffices:
    // max closing speed is ~0.4 m/tick against a 0.9 m combined radius.
    // Deterministic: fixed i<j order, exact-overlap fallback is slot-
    // indexed. James's "bunching stops goals" becomes physical — you
    // cannot dribble THROUGH a crowd any more.
    const Fixed64 min_dist = kPlayerRadius + kPlayerRadius;
    const Fixed64 min_dist_sq = min_dist * min_dist;
    for (SlotIndex i = 0; i + 1 < players_.size(); ++i) {
        if (sent_off_[i]) continue;
        for (SlotIndex j = i + 1; j < players_.size(); ++j) {
            if (sent_off_[j]) continue;   // Law 12.4: he has left the field
            Vec2 d{players_[j].pos.x - players_[i].pos.x,
                   players_[j].pos.y - players_[i].pos.y};
            const Fixed64 dsq = math::lengthSquared(d);
            if (dsq >= min_dist_sq) continue;
            if (dsq.raw == 0) {
                // Exact overlap: separate along x, lower slot goes -x.
                d = Vec2{Fixed64::fromFraction(1, 100), Fixed64::zero()};
            }
            const Fixed64 dist = math::length(d);
            const Vec2 n = (dist.raw == 0)
                               ? Vec2{Fixed64::one(), Fixed64::zero()}
                               : Vec2{d.x / dist, d.y / dist};
            const Fixed64 push = (min_dist - dist) * Fixed64::fromFraction(1, 2);
            players_[i].pos.x -= n.x * push;
            players_[i].pos.y -= n.y * push;
            players_[j].pos.x += n.x * push;
            players_[j].pos.y += n.y * push;
        }
    }

    // Re-clamp after collision pushes.
    const Fixed64 m2 = Fixed64::fromInt(2);
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        if (sent_off_[i]) continue;   // Law 12.4: off the field, not kept on it
        PlayerState& p = players_[i];
        if (p.pos.x > half_x_ + m2) p.pos.x = half_x_ + m2;
        if (p.pos.x < -half_x_ - m2) p.pos.x = -half_x_ - m2;
        if (p.pos.y > half_y_ + m2) p.pos.y = half_y_ + m2;
        if (p.pos.y < -half_y_ - m2) p.pos.y = -half_y_ - m2;
    }
}

void World::tickDives() {
    // Keeper dives (G4.51): consumed here, before movement, so the launch
    // tick already flies. Only a keeper, on his feet, without the ball.
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        if (sent_off_[i]) continue;
        if (actions_[i] != Action::Dive) continue;
        actions_[i] = Action::None;
        PlayerState& p = players_[i];
        if (!keeper_[i] || p.recovery_ticks > 0 || p.dive_ticks > 0) continue;
        if (ball_.owner && *ball_.owner == i) continue;
        Vec2 desire = intents_[i].move;
        if (carry_share_.raw > 0 && ball_.owner && *ball_.owner == i && clock_.tick() < hold_until_tick_) {
            const Fixed64 cs = carryShare(i);
            desire = Vec2{desire.x * cs, desire.y * cs};
        }
        if (desire.x.raw == 0 && desire.y.raw == 0) continue;
        const Vec2 dir = math::normalized(desire);
        const Fixed64 dive = bodies_[i].diveSpeed();
        p.vel = Vec3{dir.x * dive, dir.y * dive, Fixed64::zero()};
        p.dive_ticks = loco_.diveAirTicks();
        p.face = dir;
    }
}

void World::tickTackles(std::vector<MatchEvent>& events) {
    // Committed dives (G4.6). Resolved BEFORE kicks, so a well-timed
    // tackle blocks the shot that was about to fire. Only non-owners
    // tackle; only an OPPONENT'S carried ball can be won; a lunge at
    // nothing still costs the recovery (the whiff).
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        if (sent_off_[i]) continue;
        if (actions_[i] != Action::Tackle) continue;
        actions_[i] = Action::None;
        PlayerState& tackler = players_[i];
        if (tackler.recovery_ticks > 0) continue;
        if (ball_.owner && *ball_.owner == i) continue;  // you HAVE it

        const bool opponents_ball =
            !heldRestart() && ball_.owner &&
            players_[*ball_.owner].team != tackler.team;
        const Vec2 d{ball_.pos.x - tackler.pos.x,
                     ball_.pos.y - tackler.pos.y};
        const bool in_reach =
            math::lengthSquared(d) <= kTackleReach * kTackleReach &&
            ball_.pos.z < Fixed64::one();

        if (!opponents_ball || !in_reach) {
            tackler.recovery_ticks = kTackleMissRecovery;  // whiffed
            tackler.recovery_kind = 1;
            continue;
        }

        // Law 12 (G5.28): the challenge is a foul at the real share for its third
        // (from the tackler's own goal). G5.40 (Law 14): inside his own penalty
        // area at the area's own real share, and the restart is a penalty from the
        // mark. Advantage: play on (the carrier keeps it); else the restart, dead a
        // real roll.
        {
            const Fixed64 own = (ball_.pos.x * attackDir(tackler.team)) + half_x_;
            const int third = own < Fixed64::fromInt(35) ? 0 : own < Fixed64::fromInt(70) ? 1 : 2;
            const bool own_box = own < pitch_.penaltyAreaDepth() && math::fx_abs(ball_.pos.y) < pitch_.penaltyAreaHalfWidth();
            const Fixed64 f = (detNoise(match_seed_, clock_.tick(), i, 15) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
            const Fixed64 fp = own_box ? foul_p_area_ : foul_p_[third];
            if (fp.raw > 0 && f < fp) {
                ++fouls_[tackler.team & 1];
                events.push_back({MatchEventType::Foul, tackler.team});
                tackler.recovery_ticks = kTackleMissRecovery;
                tackler.recovery_kind = 1;
                const Fixed64 a = (detNoise(match_seed_, clock_.tick(), i, 16) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
                bool no_adv = false;
                {   // Law 12.1/12.4 (mig 5384): careless → the free kick alone; reckless → a caution; excessive force →
                    // sent off. The shares are the real ones of fouls carded (StatsBomb PL 15/16, 9,512 fouls: 1,040
                    // cautions with the second ones, 29 straight reds); a second caution sends him off.
                    FH_BEHAVIOUR(law_foul_severity);
                    const Fixed64 c = (detNoise(match_seed_, clock_.tick(), i, 17) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
                    // Law 12.4: serious foul play or a second caution → no advantage (the clear goal chance it excepts
                    // is not read yet): play stops and he goes. A caution after advantage is shown at the next stoppage.
                    bool off = false;
                    if (card_red_p_.raw > 0 && c < card_red_p_) { sendOff(i, events); off = true; }
                    else if (card_yellow_p_.raw > 0 && c < card_red_p_ + card_yellow_p_) off = caution(i, events);
                    if (match_ended_) return;   // abandoned (Law 3): the next match's kick-off is set
                    if (off) no_adv = true;
                }
                if (a >= foul_adv_ || no_adv) {
                    const std::uint8_t fouled = players_[*ball_.owner].team;
                    if (own_box) {   // the mark: 11 m out from the fouler's goal line
                        const Fixed64 gx = ownGoalX(tackler.team);
                        const Fixed64 mark = gx + attackDir(tackler.team) * pitch_.penaltyMarkDistance();
                        awardRestart(MatchEventType::Penalty, fouled, Vec3{mark, Fixed64::zero(), Fixed64::zero()}, events);
                    } else {
                        awardRestart(MatchEventType::FreeKick, fouled, Vec3{ball_.pos.x, ball_.pos.y, Fixed64::zero()}, events);
                    }
                    restart_ready_tick_ = clock_.tick() + deadRoll(fk_dead_lo_, fk_dead_hi_, i);
                    return;
                }
                continue;
            }
        }
        // Outcome by the tackler's level skill, deterministic noise.
        const PlayerSkill& lv = skillOf(i);
        const int skill =
            lv.tackle_success_pct > 0 ? lv.tackle_success_pct : 70;
        const Fixed64 roll = detNoise(match_seed_, clock_.tick(), i, 6);
        // roll in [-1,1) → success iff (roll+1)/2 < skill%.
        const bool won =
            (roll + Fixed64::one()) <
            Fixed64::fromFraction(skill, 50);  // skill% of the [0,2) span
        if (won) {
            // A won tackle (G4.24) is a CLEAN WIN most of the time — the
            // tackler comes away with it and the dispossessed carrier is
            // off balance — else the ball squirts SIDEWAYS, across the
            // carrier's line: a true 50/50. The old poke drove the ball
            // from the tackler THROUGH the ball line, i.e. from a front-on
            // tackle straight back to the carrier's feet: world matches
            // won 52 tackles and changed possession 5 times.
            const SlotIndex carrier = *ball_.owner;
            PlayerState& cp = players_[carrier];
            cp.recovery_ticks = kDispossessedRecovery;
            cp.recovery_kind = 2;
            ball_.contest_ticks = 0;
            touchedBy(tackler.team, true, 1);
            box_clear_team_ = 0xFF;
            losing_team_ = cp.team;
            turnover_tick_ = clock_.tick();
            turnover_ball_x_ = ball_.pos.x;
            const Fixed64 r2 = detNoise(match_seed_, clock_.tick(), i, 14);
            // G5.261 (§8.367): a real tackle knocks the ball loose more often than
            // the tackler comes away with it (StatsBomb PL 15/16: next ball the tackler's side 57%, the carrier's 43%,
            // half of that his restart) — physics.tackle.clean of won tackles are his, the rest squirt.
            if ((r2 + Fixed64::one()) < tackle_clean_ * Fixed64::fromInt(2)) {
                FH_BEHAVIOUR(tackle_squirt_share);
                ball_.owner = i;  // clean
                owned_at_tick_ = clock_.tick();
                settleControl(i, Fixed64::zero());
                ball_.spin = false;   // G5.156: only an aimed loft carries backspin
                ball_.vel = Vec3{};
                firstTouch(i);   // G5.80
            } else {
                // Squirt across the carrier→ball line; side by noise sign.
                const Vec2 cb{ball_.pos.x - cp.pos.x, ball_.pos.y - cp.pos.y};
                const Fixed64 cl = math::length(cb);
                Vec2 n = cl.raw == 0 ? Vec2{Fixed64::zero(), Fixed64::one()}
                                     : Vec2{-cb.y / cl, cb.x / cl};
                if (r2.raw & 1) n = Vec2{-n.x, -n.y};
                // G5.261 (§8.367): the ball goes away from the foot that plays it — the
                // squirt leaves on the far side from the tackler (by the line he stands inside, so it goes out:
                // StatsBomb PL 15/16, tackles <5 m off the touchline 50.5% out). physics.tackle.poke_away of squirts;
                // no row = 0, the side by noise as before.
                if (tackle_away_.raw > 0) {
                    FH_BEHAVIOUR(tackle_poke_away);
                    const Fixed64 r3 = detNoise(match_seed_, clock_.tick(), i, 15);
                    if ((r3 + Fixed64::one()) < tackle_away_ * Fixed64::fromInt(2)) {
                        const Vec2 tb{ball_.pos.x - tackler.pos.x, ball_.pos.y - tackler.pos.y};
                        if (n.x * tb.x + n.y * tb.y < Fixed64::zero()) n = Vec2{-n.x, -n.y};
                    }
                }
                flight_tick_ = clock_.tick();
                ball_.owner.reset();
                ball_.spin = false;   // G5.156: only an aimed loft carries backspin
                ball_.vel = Vec3{n.x * tackle_poke_,
                                 n.y * tackle_poke_, Fixed64::zero()};
                ball_.kick_alive = kKickAliveTicks;
            }
            tackler.recovery_ticks = kTackleWinRecovery;
            tackler.recovery_kind = 1;
            events.push_back({MatchEventType::TackleWon, tackler.team});
            { ActionRecord r; r.slot = static_cast<std::uint8_t>(i); r.done = Done::TackleWon; r.act = Action::Tackle; r.from = Vec2{tackler.pos.x, tackler.pos.y}; action_log_.push_back(r); }   // R2
        } else {
            tackler.recovery_ticks = kTackleMissRecovery;  // beaten
            tackler.recovery_kind = 1;
            events.push_back({MatchEventType::TackleLost, tackler.team});
            { ActionRecord r; r.slot = static_cast<std::uint8_t>(i); r.done = Done::TackleLost; r.act = Action::Tackle; r.from = Vec2{tackler.pos.x, tackler.pos.y}; action_log_.push_back(r); }   // R2
        }
    }
}

void World::tickPossessionAndKicks(std::vector<MatchEvent>& events) {
    pending_events_ = &events;
    // ── carry ───────────────────────────────────────────────────────────
    if (ball_.owner) {
        const PlayerState& o = players_[*ball_.owner];

        // Consume a latched kick before gluing, so the kick leaves from
        // the carry point of the PREVIOUS tick (feels like a real release).
        const SlotIndex kicker = *ball_.owner;
        // G5.79 (§8.180): a kick he asked for and is still setting up (ball into reach, plant foot
        // down) carries on from tick to tick, up to physics.kick.wait_ms; a new wish replaces it.
        if (pend_.act != Action::None && (pend_.slot != kicker || clock_.tick() > pend_.until)) pend_.act = Action::None;
        if (actions_[kicker] == Action::None && pend_.act != Action::None) {
            actions_[kicker] = pend_.act; carry_m_[kicker] = pend_.carry_m; pass_to_[kicker] = pend_.pass_to;
            first_time_[kicker] = pend_.first_time; die_[kicker] = pend_.die; has_aim_[kicker] = pend_.has_aim; tq_scale_[kicker] = pend_.tq_scale;
            aim_[kicker] = pend_.aim; aim_z_[kicker] = pend_.aim_z;
        } else if (actions_[kicker] != Action::None && pend_.act != Action::None &&
                   (actions_[kicker] != pend_.act || carry_m_[kicker] != pend_.carry_m)) {
            pend_.act = Action::None;   // he changed his mind
        }
        const Action act = actions_[kicker];
        // G4.92: controlled first — unless he hits it first time (G4.95).
        // G5.126 (§8.227): or the hold he drew on receipt was its one-touch slice.
        const bool ft_kick = first_time_[kicker] != 0 || (one_touch_first_ && one_touch_slot_ == kicker && one_touch_at_ == owned_at_tick_);
        const bool first_time = ft_kick && clock_.tick() < control_until_tick_;
        // G5.4: a man with time keeps it for the hold he drew on receipt. A
        // shot, a first-time hit, a keeper or a presser nearby ends that.
        bool hold_it = hold_on_ && clock_.tick() < hold_until_tick_ && act != Action::Shot &&
                       (first_time_[kicker] == 0 || hold_strict_) && !isKeeper(kicker);
        // G5.18 (§8.115): strict, the draw already holds the first-time and
        // pressed releases (real time on the ball is every receipt) — ending
        // it again on a presser or a first-time wish halved it (0.95 s v 1.47).
        for (SlotIndex i = 0; i < players_.size() && hold_it && !hold_strict_; ++i) {
            if (sent_off_[i]) continue;
            if (players_[i].team == players_[kicker].team) continue;
            const Vec2 d{players_[i].pos.x - o.pos.x, players_[i].pos.y - o.pos.y};
            // Near his own goal any presser ends it: holding there just gets him robbed.
            const Fixed64 own_d = half_x_ + o.pos.x * attackDir(players_[kicker].team);
            const Fixed64 r = own_d < Fixed64::fromInt(35) ? Fixed64::fromFraction(5, 2) : hold_press_m_;
            if (math::lengthSquared(d) < r * r) hold_it = false;
        }
        // G5.190 (§8.296): his draw is up, but he is free in his own end — he keeps it until a man closes within
        // free_hold_m (or free_hold_max_s more). A pass only: not a shot, nor a clearance or any first-time hit (first_time set).
        if (!hold_it && hold_on_ && free_hold_m_.raw > 0 && (act == Action::GroundKick || act == Action::LoftedKick || act == Action::ShortPass) && first_time_[kicker] == 0 && !ft_kick && !isKeeper(kicker) &&   // G5.252 (§8.358): nor the draw's one-touch slice
            clock_.tick() >= hold_until_tick_ &&
            clock_.tick() < hold_until_tick_ + static_cast<std::uint64_t>((free_hold_max_s_ * Fixed64::fromInt(kTickRate)).raw >> Fixed64::FRAC_BITS)) {
            const Fixed64 own_d = half_x_ + o.pos.x * attackDir(players_[kicker].team);
            if (own_d < free_hold_own_m_) {
                Fixed64 r = free_hold_m_;
                if (free_hold_q_[0].raw > 0) {   // G5.191 (§8.297): his trigger for the spell, one draw on the knots
                    const Fixed64 u = (detNoise(match_seed_, owned_at_tick_, kicker, 93) + Fixed64::one()) * Fixed64::fromInt(2);   // 0..4
                    const int qi = std::min(3, static_cast<int>(u.raw >> Fixed64::FRAC_BITS));
                    r = free_hold_q_[qi] + (free_hold_q_[qi + 1] - free_hold_q_[qi]) * (u - Fixed64::fromInt(qi));
                }
                bool free = true;
                for (SlotIndex i = 0; i < players_.size() && free; ++i)
                    if (!sent_off_[i] && players_[i].team != players_[kicker].team &&
                        math::lengthSquared(Vec2{players_[i].pos.x - o.pos.x, players_[i].pos.y - o.pos.y}) < r * r) free = false;
                if (free) hold_it = true;
            }
        }
        // G5.79 (§8.180): the strike needs the ball within reach of his kicking foot and the other
        // foot planted beside it (the footstep body, §8.178). Not yet: he waits, still on the ball.
        bool wait = false, cancel = false;
        std::uint8_t kfoot = kick_foot_.empty() ? 0 : kick_foot_[kicker];
        if (act != Action::None && players_[kicker].recovery_ticks == 0 && !hold_it &&
            (clock_.tick() >= control_until_tick_ || ft_kick) && kicks_on_ && !heldRestart() && !isKeeper(kicker)) {
            if (pend_.act == Action::None) {
                pend_ = PendingKick{kicker, act, carry_m_[kicker], pass_to_[kicker], first_time_[kicker], die_[kicker], has_aim_[kicker],
                                    chooseFoot(kicker), aim_[kicker], aim_z_[kicker], clock_.tick(), clock_.tick() + static_cast<std::uint64_t>(kick_wait_max_)};
                if (pend_.pass_to < players_.size()) pend_.mate_at = Vec2{players_[pend_.pass_to].pos.x, players_[pend_.pass_to].pos.y};
                pend_.tq_scale = tq_scale_[kicker];   // R3
            }
            kfoot = pend_.foot;
            const Vec2 db{ball_.pos.x - o.pos.x, ball_.pos.y - o.pos.y};
            const bool reach = math::lengthSquared(db) <= kick_reach_ * kick_reach_;
            const FootState& ft = feet_[kicker];
            // A first-time ball: he set his feet before it arrived — the plant is already made.
            const bool planted = !steps_.on() || ft.down[1 - kfoot] || ft_kick;
            if (!(reach && planted)) {
                if (clock_.tick() < pend_.until) wait = true;
                else if (!reach) cancel = true;   // never got to it in time: the wish is gone
            }
            if (wait) actions_[kicker] = Action::None;
            if (cancel) { actions_[kicker] = Action::None; pend_.act = Action::None; ++kicks_cancelled_; }
        }
        if (act != Action::None && !wait && !cancel && players_[kicker].recovery_ticks == 0 && !hold_it &&
            (clock_.tick() >= control_until_tick_ || ft_kick)) {
            actions_[kicker] = Action::None;
            // G5.79: struck — with which foot, and how long he set it up
            last_kick_weak_ = false; last_kick_wait_ = 0;
            if (pend_.act != Action::None && pend_.slot == kicker) {
                last_kick_wait_ = static_cast<std::uint32_t>(clock_.tick() - pend_.since);
                if (clock_.tick() > pend_.since) { ++kicks_waited_; kick_wait_ticks_ += static_cast<std::uint32_t>(clock_.tick() - pend_.since); }
                // He re-reads his mate as he strikes: the aim moves with him (a set-up of 0.1-0.5 s).
                if (clock_.tick() > pend_.since && has_aim_[kicker] && pend_.pass_to < players_.size()) {
                    aim_[kicker].x += players_[pend_.pass_to].pos.x - pend_.mate_at.x;
                    aim_[kicker].y += players_[pend_.pass_to].pos.y - pend_.mate_at.y;
                }
                pend_.act = Action::None;
            }
            strike_at_goal_ = act == Action::Shot;   // 12/01: a shot (penalties and free kicks too), for physics.keeper.shots_only
            if (kicks_on_ && !heldRestart() && !isKeeper(kicker) && kicker < kick_foot_.size()) {
                kick_foot_[kicker] = kfoot;
                kick_kind_[kicker] = act == Action::Shot ? 3 : act == Action::LoftedKick ? 2 : act == Action::GroundKick ? 1 : 0;
                last_kick_weak_ = kfoot != strong_[kicker];
            }
            // Direction: live desire when pushing a direction, else facing.
            Vec2 desire = intents_[*ball_.owner].move;
            Vec2 dir = (desire.x.raw != 0 || desire.y.raw != 0)
                           ? math::normalized(desire)
                           : o.face;
            if (has_aim_[kicker]) {   // G5.29: at the point he aimed, from where the ball is now (G5.78: it rolls)
                const Vec2 to{aim_[kicker].x - ball_.pos.x, aim_[kicker].y - ball_.pos.y};
                if (to.x.raw != 0 || to.y.raw != 0) dir = math::normalized(to);
            }

            // Execution noise (G4.3): rotate the kick by a level-scaled
            // deterministic error and scale its power. A pro's error is a
            // couple of degrees; a U-10 sprays it. Zero params = exact,
            // which is the baseline every pre-G4.3 golden locks.
            const PlayerSkill& lv = skillOf(kicker);
            Fixed64 power_scale = Fixed64::one();
            if (lv.kick_angle_err_deg != 0 || lv.kick_power_err_pct != 0 ||
                act == Action::Shot) {
                const Fixed64 n1 =
                    detNoise(match_seed_, clock_.tick(), kicker, 1);
                const Fixed64 n2 =
                    detNoise(match_seed_, clock_.tick(), kicker, 2);
                // degrees → radians: deg * 2π/360 ≈ deg * 71/4068.
                // Short feet-to-feet balls are easier than drives/chips:
                // half the angle error on a ShortPass, full on a drive,
                // 1.25x on a loft.
                Fixed64 kind_scale = Fixed64::one();
                if (act == Action::ShortPass)
                    kind_scale = Fixed64::fromFraction(1, 2);
                else if (act == Action::LoftedKick)
                    kind_scale = Fixed64::fromFraction(5, 4);
                if (first_time) kind_scale = kind_scale * Fixed64::fromFraction(3, 2);   // G4.95 [FH]
                // R3 (11/30, a rating for every action): his rating for THIS kick's technique (GameServer names it from the
                // orders, TechniqueOf) — 50 = ×1, 100 = ×0.5, 0 = ×1.5. 1000 (no rating / switched off) = as before.
                const Fixed64 tq = Fixed64::fromFraction(tq_scale_[kicker], 1000);
                kind_scale = kind_scale * tq;
                // Shooting is HARD at any level: a flat +5 degrees of
                // match-pressure error on shots, on top of level error.
                // (18 m/s strikes at 1-degree error converted like
                // penalties — nobody finishes like that from 20 m.)
                const bool shot = act == Action::Shot;
                // G5.37 (§8.135): the brain's shot goes where the real ones went —
                // its aim IS the drawn crossing point, misses included — so no
                // angle error on top. A human's shot keeps it.
                const std::int32_t deg = shot && has_aim_[kicker] ? 0 :
                    (shot && lv.shot_angle_err_deg >= 0 ? lv.shot_angle_err_deg
                                                        : lv.kick_angle_err_deg) +
                    (shot ? 5 : 0);
                const Fixed64 ang = n1 * kind_scale *
                    Fixed64::fromInt(deg) *
                    Fixed64::fromFraction(71, 4068);
                const Fixed64 c = math::fx_cos(ang);
                const Fixed64 sn = math::fx_sin(ang);
                dir = Vec2{dir.x * c - dir.y * sn, dir.x * sn + dir.y * c};
                power_scale = Fixed64::one() +
                    n2 * tq * Fixed64::fromFraction(
                             shot && lv.shot_power_err_pct >= 0 ? lv.shot_power_err_pct
                                                                : lv.kick_power_err_pct,
                             100);   // R3: × his technique scale too
            }
            // G5.8 (§8.106): a clearance (first time, lofted) is hurried and
            // hit for safety, not placed: physics.kick.clear_err_deg either
            // side of the aim, like a headed clearance. No row = off. [FH fit
            // to StatsBomb PL 2015/16 clearance outcomes]
            if (clear_err_.raw > 0 && act == Action::LoftedKick && first_time_[kicker] != 0 && !isKeeper(kicker)) {
                const Fixed64 n3 = detNoise(match_seed_, clock_.tick(), kicker, 24);
                const Fixed64 ang = n3 * clear_err_ * Fixed64::fromFraction(71, 4068);
                const Fixed64 c = math::fx_cos(ang), sn = math::fx_sin(ang);
                dir = Vec2{dir.x * c - dir.y * sn, dir.x * sn + dir.y * c};
            }
            // G5.79 (§8.180): off his weak foot a pass strays a little more (PL 15/16: completion 1-2
            // points lower short, 58.8 → 54.2% at 30 m+); shots don't (goals per shot level — he takes
            // them when the chance is easy). physics.kick.weak_deg either side.
            if (last_kick_weak_ && act != Action::Shot && weak_deg_.raw > 0) {
                const Fixed64 n4 = detNoise(match_seed_, clock_.tick(), kicker, 53);
                const Fixed64 ang = n4 * weak_deg_ * Fixed64::fromFraction(71, 4068);
                const Fixed64 c = math::fx_cos(ang), sn = math::fx_sin(ang);
                dir = Vec2{dir.x * c - dir.y * sn, dir.x * sn + dir.y * c};
            }
            // Law 15 (G5.2): whatever he pressed, it's a throw — from behind
            // and over his head, on the touchline, onto the pitch, at the
            // range of an arm.
            const bool held = heldRestart();
            ball_.spin = false;   // G5.156: set by the aimed loft below
            const MatchEventType kind = restart_kind_;
            if (held && kind == MatchEventType::ThrowIn) {
                Fixed64 d = carry_m_[kicker] > 0 ? Fixed64::fromInt(carry_m_[kicker]) : Fixed64::fromInt(12);
                if (d > officials_.throwMaxM()) d = officials_.throwMaxM();
                const Fixed64 v = ball_flight_.throwSpeed(d) * power_scale;
                if (dir.y * restart_spot_.y > Fixed64::zero()) dir.y = -dir.y;
                ball_.pos = Vec3{restart_spot_.x, restart_spot_.y, kThrowHeight};
                ball_.vel = Vec3{dir.x * v, dir.y * v, v * kLoftLaunchRatio};
            } else if (act == Action::GroundKick) {
                const Fixed64 v = (carry_m_[kicker] > 0 ? (die_[kicker] ? dieAtSpeed(Fixed64::fromInt(carry_m_[kicker]))
                                                                        : passSpeed(Fixed64::fromInt(carry_m_[kicker])))
                                                        : kGroundKickSpeed) * power_scale;
                ball_.vel = Vec3{dir.x * v, dir.y * v, Fixed64::zero()};
            } else if (act == Action::Shot) {
                // Strike power is a SKILL (G4.14): a level's hardest shot
                // is its control speed + 6 — you can't strike what you
                // can't control. A U-10 "blast" is 12 m/s (his own
                // keeper's hands cap); only the top bands hit the full
                // 24 m/s that outfielders (cap 20) can't even touch.
                Fixed64 top = kShotSpeed;
                if (lv.control_speed_mps > 0) {
                    const Fixed64 ceil =
                        Fixed64::fromInt(lv.control_speed_mps + 12);
                    if (ceil < top) top = ceil;
                }
                const Fixed64 v = top * power_scale;
                ball_.vel = Vec3{dir.x * v, dir.y * v, Fixed64::zero()};
                // G5.37: an aimed height — the lift that crosses the aim point at
                // aim_z, solved on the free ball's own law (drag + gravity).
                if (has_aim_[kicker] && aim_z_[kicker].raw > 0)
                    ball_.vel.z = shotLift(v, math::length(Vec2{aim_[kicker].x - o.pos.x, aim_[kicker].y - o.pos.y}), aim_z_[kicker]);
            } else if (act == Action::ShortPass) {
                const Fixed64 v = (carry_m_[kicker] > 0 ? passSpeed(Fixed64::fromInt(carry_m_[kicker]))
                                                        : kShortPassSpeed) * power_scale;
                ball_.vel = Vec3{dir.x * v, dir.y * v, Fixed64::zero()};
            } else if (carry_m_[kicker] > 0) {
                // Aimed loft (G4.48): the launch speed (rise = r · v) whose
                // first bounce lands carry_m away — solved WITH air drag
                // since G4.87 (core::BallFlight). The power error scales
                // both, so a 10% miss is ~20% of the carry.
                const std::int32_t cap = lv.kick_range_m;
                const Fixed64 d = Fixed64::fromInt(
                    cap > 0 && carry_m_[kicker] > cap ? cap : carry_m_[kicker]);
                const int lvl = loftLevel(kicker);   // G5.155: its flight from the real spread
                const Fixed64 v = ball_flight_.launchSpeed(d, lvl) * power_scale;
                ball_.vel = Vec3{dir.x * v, dir.y * v, v * ball_flight_.ratio(d, lvl)};   // G5.84: its angle by carry
                ball_.spin = ball_flight_.spins(d, lvl);   // G5.156 (§8.261): struck with backspin
            } else {
                const Fixed64 v = kLoftKickSpeed * power_scale;
                ball_.vel = Vec3{dir.x * v, dir.y * v,
                                 kLoftKickRise * power_scale};
            }
            {   // R2: what he just did, for the technique classifier (record only)
                ActionRecord r;
                r.slot = static_cast<std::uint8_t>(kicker); r.done = held && kind == MatchEventType::ThrowIn ? Done::Throw : Done::Kick;
                r.act = act; r.first_time = ft_kick; r.die = die_[kicker] != 0; r.weak = last_kick_weak_; r.aimed = has_aim_[kicker] != 0;
                r.restart = held ? kind : MatchEventType::FullTime; r.carry_m = carry_m_[kicker];
                r.from = Vec2{o.pos.x, o.pos.y}; r.speed = math::length(Vec2{ball_.vel.x, ball_.vel.y}); r.rise = ball_.vel.z;
                r.to = carry_m_[kicker] > 0 ? Vec2{o.pos.x + dir.x * Fixed64::fromInt(carry_m_[kicker]), o.pos.y + dir.y * Fixed64::fromInt(carry_m_[kicker])} : r.from;
                {   // past their second-last man (the offside line's man, Law 11) — a through ball when weighted to die
                    const Fixed64 sg = attackDir(players_[kicker].team);
                    Fixed64 d1 = -Fixed64::fromInt(999), d2 = -Fixed64::fromInt(999);   // deepest two of theirs, along our attack
                    for (SlotIndex j = 0; j < players_.size(); ++j) {
                        if (sent_off_[j]) continue;
                        if (players_[j].team == players_[kicker].team) continue;
                        const Fixed64 v = players_[j].pos.x * sg;
                        if (v > d1) { d2 = d1; d1 = v; } else if (v > d2) d2 = v;
                    }
                    r.beyond_line = r.to.x * sg > d2;
                }
                action_log_.push_back(r);
            }
            ball_.owner.reset();
            box_clear_team_ = 0xFF;  // kicked: the goal kick is in play
            flight_tick_ = clock_.tick();
            shot_flight_tick_ = act == Action::Shot ? flight_tick_ : ~std::uint64_t{0};   // G5.163: this flight is a shot
            kick_tick_ = flight_tick_;   // G5.165: struck (not a block / bobble)
            if (act != Action::Shot && !held) { pass_kick_tick_ = flight_tick_; pass_kick_pos_ = Vec2{ball_.pos.x, ball_.pos.y}; ++charge_.kicks;
                pass_kick_act_ = static_cast<int>(act) & 3;
                Fixed64 nd = Fixed64::fromInt(99);
                for (SlotIndex j = 0; j < players_.size(); ++j)
                    if (!sent_off_[j] && players_[j].team != players_[kicker].team && !keeper_[j]) {
                        const Fixed64 dj = math::lengthSquared(Vec2{players_[j].pos.x - o.pos.x, players_[j].pos.y - o.pos.y});
                        if (dj < nd) nd = dj;
                    }
                pass_kick_pressed_ = nd < Fixed64::one() ? 0 : nd < Fixed64::fromInt(4) ? 1 : nd < Fixed64::fromInt(9) ? 2 : nd < Fixed64::fromInt(25) ? 3 : 4;
                ++charge_.by_kicks[pass_kick_act_][pass_kick_pressed_];
                {   const Fixed64 t = half_y_ - math::fx_abs(o.pos.y);
                    const Fixed64 g = half_x_ - o.pos.x * attackDir(players_[kicker].team);   // m off the goal he attacks
                    ++charge_.tl[t < Fixed64::fromInt(5) ? 0 : t < Fixed64::fromInt(10) ? 1 : t < Fixed64::fromInt(20) ? 2 : 3];
                    ++charge_.gl[g < Fixed64::fromInt(18) ? 0 : g < Fixed64::fromInt(35) ? 1 : g < Fixed64::fromInt(70) ? 2 : 3]; }   // G5.165
                {   // G5.167 (§8.273): where every man stood, and the kicker's widest mate on each side
                    auto band = [](Fixed64 t) { return t < Fixed64::fromInt(5) ? 0 : t < Fixed64::fromInt(10) ? 1 : t < Fixed64::fromInt(20) ? 2 : 3; };
                    const bool up = o.pos.y.raw >= 0;
                    Fixed64 wn = Fixed64::fromInt(99), wf = Fixed64::fromInt(99);
                    for (SlotIndex j = 0; j < players_.size() && j < pass_kick_y_.size(); ++j) {
                        pass_kick_y_[j] = players_[j].pos.y;
                        if (sent_off_[j] || players_[j].team != players_[kicker].team || keeper_[j]) continue;
                        const Fixed64 tn = half_y_ - (up ? players_[j].pos.y : -players_[j].pos.y);
                        const Fixed64 tf = half_y_ - (up ? -players_[j].pos.y : players_[j].pos.y);
                        if (tn < wn) wn = tn;
                        if (tf < wf) wf = tf;
                    }
                    ++charge_.widest[0][band(wn)]; ++charge_.widest[1][band(wf)]; } }
            ball_.kick_alive = kKickAliveTicks;
            ball_.last_kicker = kicker;
            ball_.kicker_lockout = kKickerLockoutTicks;
            ball_.pass_to = pass_to_[kicker];
            touchedBy(players_[kicker].team, false);
            if (held) {
                penalty_open_ = restart_kind_ == MatchEventType::Penalty;   // Law 7.4: open until completed
                restart_team_ = 0xFF;   // played: the dead ball is live
                // Law 11.3: no offside offence from a throw-in, goal kick
                // or corner. Until G5.2 all three armed the flag.
                offside_mask_ = 0;
                called_mask_ = 0;
                offside_team_ = 0xFF;
                return;
            }

            // Arm offside (G4.8). Second-last OPPONENT line (keeper
            // counts), the ball, and the halfway line all per the law.
            const std::uint8_t kt = players_[kicker].team;
            const Fixed64 os = attackDir(kt);
            Fixed64 d1 = Fixed64::fromInt(-1000), d2 = d1;
            for (SlotIndex j = 0; j < players_.size(); ++j) {
                if (sent_off_[j]) continue;
                if (players_[j].team == kt) continue;
                const Fixed64 depth = players_[j].pos.x * os;
                if (depth > d1) { d2 = d1; d1 = depth; }
                else if (depth > d2) { d2 = depth; }
            }
            (void)d1; (void)d2;
            // G4.88: the assistant judges it from where he stands; the truth
            // is kept beside his call (core::Officials).
            last_call_ = officials_.judgeOffsidePosition(*this, kicker);
            offside_team_ = kt;
            offside_mask_ = last_call_.truth;
            called_mask_ = last_call_.called;
            return;  // free-ball physics integrates it this same tick
        }

        // G5.2: a held restart isn't carried. A corner or goal kick sits on
        // its spot; a throw is in his hands over his head, on the line.
        if (heldRestart()) {
            ball_.pos = restart_spot_;
            if (restart_kind_ == MatchEventType::ThrowIn) ball_.pos.z = kThrowHeight;
            ball_.spin = false;   // G5.156: only an aimed loft carries backspin
            ball_.vel = Vec3{};
            return;
        }

        // The first touch settles it at his feet (and he keeps it there while he controls it); the
        // roll starts after. First touches as their own model: roadmap slice 3/4.
        if (!dribble_on_ || isKeeper(*ball_.owner) || (!first_touch_on_ && (clock_.tick() <= owned_at_tick_ + 1 || clock_.tick() < control_until_tick_))) {
            // Glue [v1]: ball rides at the owner's feet, ahead of facing (a keeper: in his hands).
            ball_.pos = Vec3{o.pos.x + o.face.x * kBallCarryLead,
                             o.pos.y + o.face.y * kBallCarryLead, Fixed64::zero()};
            ball_.vel = o.vel;
        } else {
            // G5.78 (§8.179): the ball rolls; he touches it. Between touches it runs on the
            // grass under the roll decay like any ball; he touches it when it is within his
            // reach and back to his touch gap for his speed (or drifting off his line), sending
            // it the way he wants to go just hard enough to run out to the real farthest-ahead
            // before he reaches it again (DFL carries, benchmarks_tracking_carry.py).
            ball_.pos.z = Fixed64::zero(); ball_.vel.z = Fixed64::zero();
            // G5.81 (§8.182): his deferred first touch, now his carrier orders are in.
            if (touch_due_ != 0xFF && !(touch_due_ == *ball_.owner && clock_.tick() == owned_at_tick_)) {   // a tackle won this tick: next tick
                const SlotIndex due = touch_due_;
                touch_due_ = 0xFF;
                if (due == *ball_.owner && touch_due_owned_ == owned_at_tick_) playFirstTouch(due);
            }
            ball_.pos.x += ball_.vel.x * kTickDt; ball_.pos.y += ball_.vel.y * kTickDt;
            ball_.vel.x = ball_.vel.x * kBallRollDecayPerTick; ball_.vel.y = ball_.vel.y * kBallRollDecayPerTick;
            const SlotIndex c = *ball_.owner;
            // He plays it the way he is going, steering a little toward where he wants to go.
            Vec2 want = intents_[c].move;
            if (math::lengthSquared(want) < Fixed64::fromFraction(1, 100)) want = o.face;
            want = math::normalized(want);
            const Fixed64 vo0 = math::length(Vec2{o.vel.x, o.vel.y});
            Vec2 dir = want;
            const bool turning_back = vo0 > Fixed64::one() && (o.vel.x * want.x + o.vel.y * want.y).raw < 0;
            if (vo0 > Fixed64::one() && !turning_back) {   // turning back: he drags it the new way
                const Vec2 vd{o.vel.x / vo0, o.vel.y / vo0};
                dir = math::normalized(Vec2{vd.x * Fixed64::fromFraction(7, 10) + want.x * Fixed64::fromFraction(3, 10),
                                            vd.y * Fixed64::fromFraction(7, 10) + want.y * Fixed64::fromFraction(3, 10)});
            }
            const Vec2 d{ball_.pos.x - o.pos.x, ball_.pos.y - o.pos.y};
            const Fixed64 dist = math::length(d);
            if (dist > Fixed64::fromFraction(5, 2)) {
                // Too heavy a touch, or he turned away from it: it's loose.
                ++dribble_lost_;
                ball_.owner.reset();
                ball_.contest_ticks = 0;
                ball_.kicker_lockout = 0;
                return;
            }
            const Fixed64 gap = d.x * dir.x + d.y * dir.y;
            const Fixed64 lat = math::fx_abs(d.x * dir.y - d.y * dir.x);
            const Fixed64 vo = math::length(Vec2{o.vel.x, o.vel.y});
            const int bnd = std::min(7, static_cast<int>(vo.raw >> Fixed64::FRAC_BITS));
            const bool moving = vo > Fixed64::fromFraction(1, 2) || math::lengthSquared(intents_[c].move) > Fixed64::fromFraction(1, 16);
            const bool reach = dist < Fixed64::one();
            // Pressed (an opponent within 3 m): he keeps it closer (DFL carries, pressed v free).
            bool pressed = false;
            for (SlotIndex j = 0; j < players_.size() && !pressed; ++j) {
                if (sent_off_[j]) continue;
                if (players_[j].team == o.team) continue;
                const Vec2 e{players_[j].pos.x - o.pos.x, players_[j].pos.y - o.pos.y};
                pressed = math::lengthSquared(e) < Fixed64::fromInt(9);
            }
            const Fixed64 tg = pressed ? dribble_touch_[bnd] - dribble_press_[bnd] : dribble_touch_[bnd];
            const Fixed64 pk = pressed ? dribble_peak_[bnd] - dribble_press_[bnd] : dribble_peak_[bnd];
            const bool due = gap <= tg || (lat > Fixed64::fromFraction(45, 100) && gap < pk) ||
                             (!moving && dist > Fixed64::fromFraction(3, 5));
            // A ball he is running past (behind his body, still in reach) he can take again after 0.1 s.
            const std::uint64_t gapT = gap.raw < 0 ? 3 : 9;
            if (reach && due && clock_.tick() >= last_touch_tick_ + gapT) {
                // As fast as he is going — or as he wants to go, if that is slower: a man easing up
                // touches it softer.
                const Fixed64 along = o.vel.x * dir.x + o.vel.y * dir.y;
                Fixed64 base = along.raw > 0 ? along : Fixed64::zero();
                Fixed64 wanted = math::length(intents_[c].move) * o.max_speed * bodies_[c].dribble();
                if (carry_share_.raw > 0 && clock_.tick() < hold_until_tick_) wanted = wanted * carryShare(c);   // the hold: as tickPlayers
                // ...but not slower than his body can be half a second on (footstep braking)
                const Fixed64 floor = base - steps_.brkCap(base) * Fixed64::fromFraction(1, 2);
                if (wanted < floor) wanted = floor;
                if (turning_back) base = Fixed64::zero();
                if (wanted < base) base = wanted;
                Fixed64 run = pk - (gap.raw > 0 ? gap : Fixed64::zero());
                if (run.raw < 0) run = Fixed64::zero();
                // The roll's own deceleration at the ball's speed: (1 - decay) per tick, x30.
                const Fixed64 decel = (Fixed64::one() - kBallRollDecayPerTick) * Fixed64::fromInt(kTickRate) * (base + Fixed64::one());
                Fixed64 push = moving ? math::fx_sqrt(Fixed64::fromInt(2) * decel * run) : Fixed64::zero();
                Fixed64 sp = base + push;
                // Turning back at speed he can't take it with him: he rolls it on along his run just
                // enough to die where he pulls up (his stopping distance at full braking, less the gap
                // it has; the roll loses (1 − decay)·30 m/s per metre); under 1.5 m/s he drags it the
                // new way.
                if (turning_back && vo0 > Fixed64::fromFraction(3, 2)) {
                    dir = Vec2{o.vel.x / vo0, o.vel.y / vo0};
                    Fixed64 stop = vo0 * vo0 / (Fixed64::fromInt(2) * steps_.brkCap(vo0)) - (gap.raw > 0 ? gap : Fixed64::zero());
                    if (stop.raw < 0) stop = Fixed64::zero();
                    sp = (Fixed64::one() - kBallRollDecayPerTick) * Fixed64::fromInt(kTickRate) * stop;
                }
                // G5.258 (§8.364): his touch with a man on him. A real carrier with an opponent inside 1.5 m loses it off
                // his feet from the side or behind nearly as often as from the front (DFL, THE TACKLER'S ANGLE, §8.363) —
                // no body between the man and the ball, no sight of him: the touch is knocked off its line and runs on.
                // A roll a touch by where the nearest opponent stands (in front = within 45 deg of his way to the goal he
                // attacks / side / behind); rows physics.dribble.press_err_{front,side,behind} (0 = off).
                if (press_err_on_ && !turning_back) {
                    FH_BEHAVIOUR(dribble_touch_under_pressure);
                    int qn = -1; Fixed64 qd = press_err_m_ * press_err_m_;
                    for (SlotIndex j = 0; j < players_.size(); ++j) {
                        if (sent_off_[j]) continue;
                        if (players_[j].team == o.team || keeper_[j]) continue;
                        const Fixed64 dd = math::lengthSquared(Vec2{players_[j].pos.x - o.pos.x, players_[j].pos.y - o.pos.y});
                        if (dd < qd) { qd = dd; qn = j; }
                    }
                    if (qn >= 0) {
                        const Vec2 e{players_[qn].pos.x - o.pos.x, players_[qn].pos.y - o.pos.y};
                        const Fixed64 el = math::length(e), ax = attackDir(o.team);
                        const Fixed64 cs = el.raw > 0 ? e.x * ax / el : Fixed64::zero();
                        const Fixed64 c45 = Fixed64::fromFraction(7071, 10000);
                        const int ang = cs >= c45 ? 0 : cs <= -c45 ? 2 : 1;
                        const Fixed64 u = (detNoise(match_seed_, clock_.tick(), c, 130) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
                        if (u < press_err_[ang]) {
                            const Fixed64 th = detNoise(match_seed_, clock_.tick(), c, 131) * press_err_rad_;   // ±press_err_deg off his line
                            const Fixed64 ct = math::fx_cos(th), st = math::fx_sin(th);
                            dir = Vec2{dir.x * ct - dir.y * st, dir.x * st + dir.y * ct};
                            sp = sp * press_err_heavy_;
                            if (sp < press_err_min_) sp = press_err_min_;
                            ++press_err_n_;
                        }
                    }
                }
                ball_.spin = false;   // G5.156: only an aimed loft carries backspin
                ball_.vel = Vec3{dir.x * sp, dir.y * sp, Fixed64::zero()};
                last_touch_tick_ = clock_.tick();
                ++dribble_touches_;
            }
        }

        // Law 9 (G5.2): carried over a line it's out like any other ball —
        // a dribbler used to stay in play 2 m off the grass, on the apron.
        if (math::fx_abs(ball_.pos.x) > half_x_ + ball_flight_.ball().radius() ||
            math::fx_abs(ball_.pos.y) > half_y_ + ball_flight_.ball().radius()) {
            last_touch_team_ = o.team;
            ball_.owner.reset();
            ball_.contest_ticks = 0;
            return;   // tickFreeBall sees it over the line this same tick
        }

        // G5.259 (§8.365): a man within nick_m of the carrier gets a foot to it and takes it off him — no tackle, no
        // foul (StatsBomb's Dispossessed, 13.8 a team-match beside 20.3 tackle duels). Real carriers lose it off their
        // feet from the side and behind nearly as often as from the front (DFL, THE TACKLER'S ANGLE, §8.363); ours
        // only to a man touch-tight on the ball, which he keeps in front of his body. A rate a second by where the man
        // stands (in front = within 45 deg of the carrier's way to the goal he attacks / side / behind); rows
        // physics.steal.nick_{front,side,behind}_per_s (0 = off). Each man in range rolls; lower slot first.
        if (nick_on_ && !keeper_[*ball_.owner]) {
            FH_BEHAVIOUR(dispossess_by_angle);
            const SlotIndex car = *ball_.owner;
            const Fixed64 ax = attackDir(o.team), c45 = Fixed64::fromFraction(7071, 10000);
            for (SlotIndex i = 0; i < players_.size(); ++i) {
                if (sent_off_[i]) continue;
                if (players_[i].team == o.team || keeper_[i] || players_[i].recovery_ticks > 0) continue;
                const Vec2 e{players_[i].pos.x - o.pos.x, players_[i].pos.y - o.pos.y};
                const Fixed64 el2 = math::lengthSquared(e);
                if (el2 >= nick_m_ * nick_m_) continue;
                const Fixed64 el = math::length(e), cs = el.raw > 0 ? e.x * ax / el : Fixed64::one();
                const int ang = cs >= c45 ? 0 : cs <= -c45 ? 2 : 1;
                const Fixed64 u = (detNoise(match_seed_, clock_.tick(), i, 132) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
                if (u >= nick_[ang] * kTickDt) continue;
                losing_team_ = o.team;
                turnover_tick_ = clock_.tick();
                turnover_ball_x_ = ball_.pos.x;
                players_[car].recovery_ticks = kDispossessedRecovery; players_[car].recovery_kind = 2;
                ball_.owner = i;
                ++steals_; ++nick_n_;
                owned_at_tick_ = clock_.tick();
                settleControl(i, Fixed64::zero());
                firstTouch(i);
                box_clear_team_ = 0xFF;
                ball_.contest_ticks = 0;
                return;
            }
        }
        // Touch-to-steal contest [v1]: an opponent touch-tight on the
        // carried ball for kStealTicks takes it (nearest wins, lower slot
        // breaks ties). Teammates never contest.
        const Fixed64 steal_sq = kStealRadius * kStealRadius;
        bool contested = false;
        Fixed64 best_sq{};
        SlotIndex thief = 0;
        for (SlotIndex i = 0; i < players_.size(); ++i) {
            if (sent_off_[i]) continue;
            if (i == *ball_.owner) continue;
            if (players_[i].team == players_[*ball_.owner].team) continue;
            const Vec2 d{players_[i].pos.x - ball_.pos.x,
                         players_[i].pos.y - ball_.pos.y};
            const Fixed64 dsq = math::lengthSquared(d);
            if (dsq > steal_sq) continue;
            if (!contested || dsq < best_sq) {
                contested = true;
                best_sq = dsq;
                thief = i;
            }
        }
        if (contested) {
            // G5.260 trial (§8.366): a man square in front of a carrier who
            // takes him on is a tackle in real football, not a touch-tight steal; physics.steal.front_ticks
            // (0 = kStealTicks, as before) is how long touch-tight from the front takes it.
            FH_BEHAVIOUR(steal_front_ticks);
            int need = kStealTicks;
            if (steal_front_ticks_ > 0) {
                const PlayerState& oc = players_[*ball_.owner];
                const Vec2 e{players_[thief].pos.x - oc.pos.x, players_[thief].pos.y - oc.pos.y};
                const Fixed64 el = math::length(e), ax = attackDir(oc.team);
                if (el.raw > 0 && e.x * ax / el >= Fixed64::fromFraction(7071, 10000)) need = steal_front_ticks_;
            }
            if (++ball_.contest_ticks >= need) {
                losing_team_ = players_[*ball_.owner].team;
                turnover_tick_ = clock_.tick();
                turnover_ball_x_ = ball_.pos.x;
                ball_.owner = thief;
                ++steals_;
                owned_at_tick_ = clock_.tick();
                settleControl(thief, Fixed64::zero());
                firstTouch(thief);   // G5.80: his touch, not the old carrier's roll
                box_clear_team_ = 0xFF;
                ball_.contest_ticks = 0;
            }
        } else {
            ball_.contest_ticks = 0;
        }
        return;
    }

    // G5.2: nobody touches a ball that's out (bodies on the apron included),
    // or a dead ball before the referee has it ready.
    if (out_stage_ != 0 || (restart_team_ != 0xFF && clock_.tick() < restart_ready_tick_)) return;

    // ── first-touch capture [v1 rules] + touch quality + keeper hands ──
    // Nearest in-radius player wins (lower slot breaks ties). Keepers
    // reach wider and higher and handle faster balls (G4.3b). A ball too
    // fast for the winner's CONTROL level bobbles off the touch instead
    // of sticking — a deflection, not a catch.
    const Fixed64 planar_speed_sq = ball_.vel.x * ball_.vel.x +
                                    ball_.vel.y * ball_.vel.y;

    // Body block (G4.25): a ball too fast to CONTROL still hits bodies.
    // Above the capture cap outfielders were ghosts — a 24 m/s shot
    // passed through them (world: 0% of shots blocked; real ~a quarter
    // to a third), and at 0.8 m/tick it could also tunnel past a 0.5 m
    // capture radius. Sweep this tick's path; the first OPPONENT
    // outfield body within body radius below head height rebounds it —
    // reversed, ±60° noise, 30% of its speed.
    if (planar_speed_sq > kCaptureMaxSpeed * kCaptureMaxSpeed &&
        ball_.pos.z < kBodyHeight) {
        const Vec2 a{ball_.pos.x, ball_.pos.y};
        const Vec2 step{ball_.vel.x * kTickDt, ball_.vel.y * kTickDt};
        const Fixed64 step_sq = math::lengthSquared(step);
        bool hit = false;
        Fixed64 best_t{};
        SlotIndex blocker = 0;
        for (SlotIndex i = 0; i < players_.size(); ++i) {
            if (sent_off_[i]) continue;
            if (keeper_[i]) continue;
            if (ball_.kicker_lockout > 0 && i == ball_.last_kicker) continue;
            // Opponents block; the kicker's teammates are assumed to get
            // out of the way (blocked shots are defenders' bodies).
            if (ball_.last_kicker < players_.size() &&
                players_[i].team == players_[ball_.last_kicker].team)
                continue;
            const Vec2 ap{players_[i].pos.x - a.x, players_[i].pos.y - a.y};
            Fixed64 t = step_sq.raw == 0
                            ? Fixed64::zero()
                            : (ap.x * step.x + ap.y * step.y) / step_sq;
            if (t < Fixed64::zero()) t = Fixed64::zero();
            if (t > Fixed64::one()) t = Fixed64::one();
            const Vec2 c{a.x + step.x * t - players_[i].pos.x,
                         a.y + step.y * t - players_[i].pos.y};
            if (math::lengthSquared(c) > kPlayerRadius * kPlayerRadius)
                continue;
            if (!hit || t < best_t) { hit = true; best_t = t; blocker = i; }
        }
        if (hit) { deflectOffBody(blocker); return; }
    }

    bool found = false, best_body = false;
    Fixed64 best_sq{};
    SlotIndex best = 0;
    // G5.3: a ball at head height goes to whoever wins it in the air.
    bool duel = false;
    const int header = aerialWinner(duel);
    if (header >= 0) { found = true; best = static_cast<SlotIndex>(header); }
    for (SlotIndex i = 0; header < 0 && i < players_.size(); ++i) {
        if (sent_off_[i]) continue;
        if (ball_.kicker_lockout > 0 && i == ball_.last_kicker)
            continue;  // you can't receive your own kick for half a second
        // A pass to a man (G4.81): for that same half second the passer's
        // other mates let it through — he steps over it or out of its way,
        // as the body block already assumes for shots. Traced: the man
        // beside the passer took 1 in 5 of the passes meant for someone
        // 10 m+ free, 0.1-0.3 s after the kick.
        if (ball_.kicker_lockout > 0 && ball_.pass_to != 0xFF && i != ball_.pass_to &&
            ball_.last_kicker < players_.size() && players_[i].team == players_[ball_.last_kicker].team)
            continue;
        // Dead-ball restriction (G3.2): only the awarded team may take a
        // restart's first touch.
        if (restart_team_ != 0xFF && players_[i].team != restart_team_)
            continue;
        // Law 8.2: a dropped ball is his alone; Law 8.1: no kick-off before the referee's signal.
        if (restart_team_ != 0xFF && restart_kind_ == MatchEventType::DropBall && drop_for_ != 0xFF && i != drop_for_) continue;
        if (restart_team_ != 0xFF && restart_kind_ == MatchEventType::Kickoff && !kickoffSet(i)) continue;
        const bool gk = keeper_[i];
        // G5.164 (§8.270): a ball just off a body is unread — nobody saw where it would go, so for block.unread_s after
        // a body block no outfielder gets a foot to it. Real blocked shots are next touched in play 1.2 / 1.8 / 2.6 s
        // on (quartiles), 3.8% inside 0.5 s (StatsBomb PL 2015/16, benchmarks_statsbomb_deflect.py); ours were taken
        // by the man beside the blocker within a tick, and a loose touch (the bobble) off each body in the cluster
        // took 60% off its pace three times in 0.1 s. Keepers, set for the shot, still play it.
        if (!gk && block_unread_ticks_ > 0 && block_tick_ != kNoTick && clock_.tick() < block_tick_ + block_unread_ticks_) continue;
        // G5.261 (§8.367): the two men in a won tackle are off balance — the
        // carrier dispossessed (kDispossessedRecovery), the tackler down in it (kTackleWinRecovery) — and neither gets
        // a foot to the ball it squirted until he is up. Ours took it back the next tick, 0.2-1.5 m from the tackle,
        // so a tackle by the line never went out (StatsBomb PL 15/16: <5 m off the touchline 50.5% out, ours 0-8%).
        // physics.tackle.recover_no_touch; no row = 0, they can (as before).
        if (tackle_no_touch_ && players_[i].recovery_ticks > 0 && (players_[i].recovery_kind == 1 || players_[i].recovery_kind == 2)) { FH_BEHAVIOUR(tackle_recover_no_touch); continue; }
        // G5.5 (§8.103): the man a pass is for, set for it, reaches out a leg.
        // G5.11 (§8.108): their ball in our box, a defender sticks a leg out.
        const bool box_def = box_reach_m_.raw > 0 && !gk && ball_.last_kicker < players_.size() &&
                             players_[ball_.last_kicker].team != players_[i].team &&
                             ball_.pos.x * attackDir(players_[i].team) <= -half_x_ + pitch_.penaltyAreaDepth() &&
                             math::fx_abs(ball_.pos.y) <= pitch_.penaltyAreaHalfWidth();
        // G5.37: against their ball at shot speed a keeper takes it only this
        // close (his body behind it) — the fit to the real save share; any
        // other ball (a back pass, a loose one, a cross) at his full reach.
        // 12/01 (physics.keeper.shots_only): only a STRIKE AT GOAL (a shot — penalties and free kicks too — or a header at goal)
        // shrinks his reach — their fast pass or cross dropping into his box is
        // a ball he takes at his full reach, as his read already assumes. Treated as a shot, a lofted pass from 50-60 m that
        // dropped 1-2 m from him at chest height went in untouched: 20 of 212 sim goals were passes with no shot at all
        // (docs/goals-conceded-vs-principles.md, "Sim vs real"). No row = 0 = any fast ball of theirs (as before).
        const bool their_shot = gk && planar_speed_sq > Fixed64::fromInt(144) && ball_.last_kicker < players_.size() &&
                                players_[ball_.last_kicker].team != players_[i].team &&
                                (!keeper_shots_only_ || strike_at_goal_);
        bool body_i = false;   // G5.165: he can only be hit by it
        Fixed64 reach = gk ? (their_shot && skillOf(i).keeper_shot_reach_cm >= 0 ? Fixed64::fromFraction(skillOf(i).keeper_shot_reach_cm, 100)   // 11/30: his own, from his real save %
                              : their_shot && keeper_shot_reach_.raw > 0 ? keeper_shot_reach_ : keeper_reach_)
                              : box_def ? box_reach_m_
                              : (i == ball_.pass_to && stretch_m_.raw > 0 && players_[i].team == last_touch_team_ ? stretch_m_ : controlRadius());
        // G5.165 (§8.271): their kick, inside his reaction (G4.85: his reaction + perception delay) — he hasn't moved a
        // leg for it yet: only a ball into his body touches him. With his full reach from the instant of the kick, a
        // man 1-2 m off the passer had 20% of our passes (real 6.6%), 0-1 m 52% (10.2; StatsBomb 360).
        if (react_reach_ && !gk && flight_tick_ == kick_tick_ && ball_.last_kicker < players_.size() &&
            players_[ball_.last_kicker].team != players_[i].team) {
            const Fixed64 react = body(i).reaction() + Fixed64::fromInt(skillOf(i).perception_delay_ticks) * kTickDt;
            if (Fixed64::fromInt(static_cast<std::int64_t>(clock_.tick() - kick_tick_)) * kTickDt < react) { reach = reactBody(); body_i = true; }
        }
        const Fixed64 reach_z = gk ? keeperReachZ() : kOutfieldReachZ;   // G4.94: to the chest (12/01: a keeper's hands, physics.keeper.catch_z_m)
        if (ball_.pos.z > reach_z) continue;
        // Hard cap: nobody touches a ball above the engine capture cap
        // (keepers get a hands bonus on top).
        const Fixed64 cap =
            gk ? kCaptureMaxSpeed + kKeeperHandsBonus : kCaptureMaxSpeed;
        if (planar_speed_sq > cap * cap) continue;
        const Vec2 d{players_[i].pos.x - ball_.pos.x,
                     players_[i].pos.y - ball_.pos.y};
        const Fixed64 dsq = math::lengthSquared(d);
        if (dsq > reach * reach) continue;
        // G5.4 experiment (§8.102): the share of their moving passes an
        // outfielder in reach actually takes. Off without physics.tempo.cut_share.
        // G5.11 (§8.108): inside his own penalty area a defender plays every
        // ball he can reach — real low crosses are cut out ~70% (StatsBomb PL
        // 2015/16), where cut_share's midfield rate let the box's men stand
        // 0.5 m off a slow ball and watch it go by. cut_share_box (no row =
        // cut_share) is the share there; team 0 defends -x.
        Fixed64 share = cut_share_;
        if (cut_share_box_.raw > 0 &&
            ball_.pos.x * attackDir(players_[i].team) <= -half_x_ + pitch_.penaltyAreaDepth() &&
            math::fx_abs(ball_.pos.y) <= pitch_.penaltyAreaHalfWidth())
            share = cut_share_box_;
        if (share.raw > 0 && share < Fixed64::one() && !gk && ball_.last_kicker != 0xFF && ball_.last_kicker < players_.size() &&
            players_[ball_.last_kicker].team != players_[i].team &&
            planar_speed_sq > Fixed64::fromInt(9) &&
            (detNoise(match_seed_, clock_.tick() / 15, i, 24) + Fixed64::one()) * Fixed64::fromFraction(1, 2) >= share)
            continue;
        if (!found || dsq < best_sq) {
            found = true;
            best_sq = dsq;
            best = i;
            best_body = body_i;
        }
    }
    if (!found) return;

    // Offside whistle (G4.8): a flagged teammate of the kicker taking the
    // first touch is caught — indirect free kick (dead ball) where he
    // touched it. Any opponent touch disarms the flags instead.
    if (offside_team_ != 0xFF) {
        const bool in_position = offside_mask_ & (1u << (best & 31));
        if (players_[best].team != offside_team_) {
            offside_mask_ = 0;
            called_mask_ = 0;
            offside_team_ = 0xFF;
        } else if (called_mask_ & (1u << (best & 31))) {
            // The assistant's flag stands (G4.88), right or wrong.
            if (!in_position) ++wrong_whistles_;
            const std::uint8_t awarded = offside_team_ == 0 ? 1 : 0;
            offside_mask_ = 0;
            called_mask_ = 0;
            offside_team_ = 0xFF;
            awardRestart(MatchEventType::Offside, awarded,
                         Vec3{ball_.pos.x, ball_.pos.y, Fixed64::zero()},
                         *pending_events_);
            return;
        } else if (in_position) {
            ++missed_offsides_;   // he played on: nobody flagged him
            offside_mask_ = 0;
            called_mask_ = 0;
            offside_team_ = 0xFF;
        }
    }

    if (header >= 0) { headIt(best, duel); return; }

    // G5.165 (§8.271): an opponent's touch in a pass's first 0.4 s and 8 m — where real passes are blocked (StatsBomb
    // PL 2015/16: the blocker 2.2 / 3.0 / 4.4 m from the passer, 0.1-0.3 s on). Measured, for the harness.
    const bool charge = ball_.last_kicker < players_.size() && players_[ball_.last_kicker].team != players_[best].team &&
                        flight_tick_ == pass_kick_tick_ && clock_.tick() <= pass_kick_tick_ + 12 &&
                        math::lengthSquared(Vec2{ball_.pos.x - pass_kick_pos_.x, ball_.pos.y - pass_kick_pos_.y}) < Fixed64::fromInt(64);
    // G5.165 (§8.271): their kick reached him before he reacted — it hit him; he didn't play it (a blocked pass:
    // StatsBomb PL 2015/16 11.97 a team-match, the blocker 2.2 / 3.0 / 4.4 m off the passer, 0.1-0.3 s on).
    if (best_body) {
        if (charge) { ++charge_.loose; ++charge_.by_loose[pass_kick_act_][pass_kick_pressed_]; }
        deflectOffBody(best);
        return;
    }

    // Touch quality: a ball faster than the toucher's control level
    // bobbles — deflects onward at reduced speed in a noise-rotated
    // direction — instead of sticking. Keepers add their hands bonus.
    const PlayerSkill& lv = skillOf(best);
    // Keeper handling (G4.23): a shot-speed ball (> 6 m/s) a keeper
    // reaches can still be FUMBLED, by level. Without it a level's
    // hardest shot (control + 6) equals its own keeper's catch cap, so a
    // U-10 keeper caught every U-10 shot he reached — and youth scoring
    // came almost entirely from an accidental lofted "clear" (G4.23).
    // Two thirds of fumbles parry (rebound in front of goal); a third
    // squirm THROUGH along the ball's own line, as youth spills do.
    bool fumbled = false, squirm = false;
    if (keeper_[best] && lv.keeper_fumble_pct > 0 &&
        planar_speed_sq > Fixed64::fromInt(36)) {
        const Fixed64 r = detNoise(match_seed_, clock_.tick(), best, 11);
        fumbled = (r + Fixed64::one()) <
                  Fixed64::fromFraction(lv.keeper_fumble_pct, 50);
        if (fumbled) {
            const Fixed64 r2 = detNoise(match_seed_, clock_.tick(), best, 12);
            squirm = (r2 + Fixed64::one()) < Fixed64::fromFraction(2, 3);
        }
    }
    // G5.192 (§8.298): a real keeper holds 40% of the shots he saves (StatsBomb PL 15/16 Goal Keeper saves 2.95 a
    // team-match: held 39.5%, touched out 22.8, in play 30.0, saved twice 7.7). Ours held all he could control: a shot he
    // would hold is parried at parry_share — pushed behind his line wide of the post at parry_out of those, else away
    // into play as a fumble's parry.
    bool parry_out = false;
    if (keeper_[best] && !fumbled && keeper_parry_share_.raw > 0 && flight_tick_ == shot_flight_tick_ &&
        planar_speed_sq > Fixed64::fromInt(36)) {
        const Fixed64 r = (detNoise(match_seed_, clock_.tick(), best, 94) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        if (r < keeper_parry_share_) {
            const Fixed64 r2 = (detNoise(match_seed_, clock_.tick(), best, 95) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
            if (r2 < keeper_parry_out_) parry_out = true;
            else fumbled = true;   // the in-play parry: away from goal, as G4.14
        }
    }
    if (parry_out) {
        const Fixed64 gx = ownGoalX(players_[best].team);   // his own goal line
        const Fixed64 side = ball_.pos.y.raw >= 0 ? Fixed64::one() : -Fixed64::one();
        const Fixed64 u = (detNoise(match_seed_, clock_.tick(), best, 96) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        const Vec2 at{gx - attackDir(players_[best].team) * Fixed64::fromInt(2), side * (pitch_.goalHalfWidth() + Fixed64::one() + Fixed64::fromInt(6) * u)};
        const Vec2 dir = math::normalized(Vec2{at.x - ball_.pos.x, at.y - ball_.pos.y});
        const Fixed64 sp = math::fx_sqrt(planar_speed_sq) * kBobbleKeep;
        ball_.spin = false;
        ball_.vel = Vec3{dir.x * sp, dir.y * sp, Fixed64::zero()};
        ball_.pos.z = Fixed64::zero();
        ball_.last_kicker = best;
        ball_.pass_to = 0xFF;
        ball_.kicker_lockout = kBobbleLockoutTicks;
        bad_touch_slot_ = best;
        bad_touch_tick_ = clock_.tick();
        flight_tick_ = clock_.tick();
        touchedBy(players_[best].team, true, 2);
        return;   // still nobody's ball — out behind for a corner
    }
    // Reaction touch (G4.82): an outfielder stepping across THEIR kick while
    // it still travels (3 m/s+) keeps it intercept_control_pct of the time;
    // otherwise it comes off him loose — it was 100% clean, and passes were
    // cut out 124-132 times a team a match against a pro 11.7 (of which
    // 62% kept).
    bool reaction = false;
    if (!keeper_[best] && lv.intercept_control_pct > 0 && lv.intercept_control_pct < 100 &&
        last_touch_team_ != players_[best].team && planar_speed_sq >= Fixed64::fromInt(9)) {
        const Fixed64 r = detNoise(match_seed_, clock_.tick(), best, 16);
        reaction = (r + Fixed64::one()) >= Fixed64::fromFraction(lv.intercept_control_pct, 50);
    }
    if (lv.control_speed_mps > 0 || fumbled || reaction) {
        Fixed64 ctrl = Fixed64::fromInt(lv.control_speed_mps);
        if (keeper_[best]) ctrl += kKeeperHandsBonus;
        else ctrl = controlSpeedAt(ctrl, ball_.pos.z);   // G4.94: a thigh / chest cushion
        if (fumbled || reaction || planar_speed_sq > ctrl * ctrl) {
            recordTouch(best, false);   // R2: a receive / interception / save that got away (record only)
            const Fixed64 n =
                detNoise(match_seed_, clock_.tick(), best, 5);
            const Fixed64 ang = n * Fixed64::fromFraction(71, 4068) *
                                Fixed64::fromInt(60);  // up to ±60°
            const Fixed64 c = math::fx_cos(ang);
            const Fixed64 sn = math::fx_sin(ang);
            const Vec2 v{ball_.vel.x, ball_.vel.y};
            Vec2 defl{(v.x * c - v.y * sn) * kBobbleKeep,
                      (v.x * sn + v.y * c) * kBobbleKeep};
            // A keeper's bobble is a PARRY (G4.14): he pushes the ball
            // away from his goal, never through himself into it — the
            // direction-preserving deflection had u14 keepers parrying
            // 23% of shots into their own net (measured).
            if (squirm) {
                defl = Vec2{ball_.vel.x * kBobbleKeep,
                            ball_.vel.y * kBobbleKeep};
            } else if (keeper_[best]) {
                // Away from the goal he defends: the parry carries the way his side attacks.
                if (attackSign(players_[best].team) > 0 ? defl.x.raw < 0 : defl.x.raw > 0)
                    defl.x = -defl.x;
            }
            if (charge) { ++charge_.loose; ++charge_.by_loose[pass_kick_act_][pass_kick_pressed_]; }
            ball_.spin = false;   // G5.156: only an aimed loft carries backspin
            ball_.vel = Vec3{defl.x, defl.y, Fixed64::zero()};
            ball_.pos.z = Fixed64::zero();
            ball_.last_kicker = best;
            ball_.pass_to = 0xFF;
            ball_.kicker_lockout = kBobbleLockoutTicks;
            bad_touch_slot_ = best;
            bad_touch_tick_ = clock_.tick();
            flight_tick_ = clock_.tick();
            touchedBy(players_[best].team, true, keeper_[best] ? 3 : 4);
            return;  // still nobody's ball
        }
    }

    if (!charge && flight_tick_ == pass_kick_tick_ && ball_.last_kicker < players_.size() && players_[ball_.last_kicker].team == players_[best].team) {   // G5.166: where a pass is received
        const Fixed64 t = half_y_ - math::fx_abs(ball_.pos.y);
        ++charge_.rtl[t < Fixed64::fromInt(5) ? 0 : t < Fixed64::fromInt(10) ? 1 : t < Fixed64::fromInt(20) ? 2 : 3];
        if (t < Fixed64::fromInt(5) && best < pass_kick_y_.size()) {   // G5.167: where he stood at the kick
            const Fixed64 w = half_y_ - math::fx_abs(pass_kick_y_[best]);
            ++charge_.rtl0_from[w < Fixed64::fromInt(5) ? 0 : w < Fixed64::fromInt(10) ? 1 : w < Fixed64::fromInt(20) ? 2 : 3];
        }
    }
    if (charge) { ++charge_.kept; ++charge_.by_kept[pass_kick_act_][pass_kick_pressed_]; }
    // Possession swap = the transition moment (KNVB's 3rd/4th moment).
    if (last_touch_team_ != players_[best].team) {
        losing_team_ = last_touch_team_;
        turnover_tick_ = clock_.tick();
        turnover_ball_x_ = ball_.pos.x;
    }
    recordTouch(best, true);   // R2: a pass received / intercepted, a shot held (record only)
    ball_.owner = best;
    owned_at_tick_ = clock_.tick();
    settleControl(best, math::fx_sqrt(planar_speed_sq));
    ball_.spin = false;   // G5.156: only an aimed loft carries backspin
    ball_.vel = Vec3{};
    firstTouch(best);
    ball_.pos.z = Fixed64::zero();  // keepers bring a high ball down
    ball_.kick_alive = 0;
    ball_.kicker_lockout = 0;
    ball_.contest_ticks = 0;
    touchedBy(players_[best].team, false);
    // A kick-off or free kick is live at the first touch; a throw, goal kick
    // or corner when he plays it (G5.2).
    if (!heldRestart()) {
        // G5.182 (§8.288): the free kick's taker — his spell on it is a set piece (Brain may deliver it into the box)
        if (restart_team_ != 0xFF && (restart_kind_ == MatchEventType::FreeKick || restart_kind_ == MatchEventType::Offside)) { fk_taker_ = best; fk_tick_ = owned_at_tick_; }
        restart_team_ = 0xFF;
    }
}

void World::tickFreeBall(std::vector<MatchEvent>& events) {
    if (ball_.owner) return;
    if (ball_.kicker_lockout > 0) --ball_.kicker_lockout;

    // Vertical: drag (G4.87, core::BallFlight) and gravity while airborne,
    // bounce on impact.
    const bool airborne = ball_.pos.z.raw > 0 || ball_.vel.z.raw != 0;
    if (airborne) {
        ball_flight_.step(ball_.vel, ball_.spin);
        ball_.vel.z -= kGravity * kTickDt;
    }

    const Vec3 was = ball_.pos;
    ball_.pos += ball_.vel * kTickDt;
    hitWoodwork(was);   // Law 1/10: the frame stands in the goal line

    if (ball_.pos.z.raw < 0) {
        ball_.pos.z = Fixed64::zero();
        const Fixed64 impact = -ball_.vel.z;
        ball_.vel.z = (impact > kBounceDeadSpeed)
                          ? impact * kBallRestitution
                          : Fixed64::zero();
        ball_.spin = false;   // G5.156: the bounce takes the backspin's lift
        if (impact > kBounceDeadSpeed) {
            ball_.vel.x = ball_.vel.x * kBounceSkid;
            ball_.vel.y = ball_.vel.y * kBounceSkid;
        }
    }

    // Ground roll [v1]: multiplicative decay + snap-to-rest (suppressed
    // during the kick-alive runway so short passes reach their receiver).
    if (ball_.pos.z.raw == 0 && ball_.vel.z.raw == 0) {
        ball_.vel.x = ball_.vel.x * kBallRollDecayPerTick;
        ball_.vel.y = ball_.vel.y * kBallRollDecayPerTick;
        if (ball_.kick_alive > 0) {
            --ball_.kick_alive;
        } else if (math::fx_abs(ball_.vel.x) < kBallRestThreshold &&
                   math::fx_abs(ball_.vel.y) < kBallRestThreshold) {
            ball_.vel.x = Fixed64::zero();
            ball_.vel.y = Fixed64::zero();
        }
    }

    // G5.2: over a line, play has stopped: the ball runs on, the call comes.
    if (out_stage_ != 0) {
        tickBallOut(events);
        return;
    }
    crossedLine(events);
}

bool World::wholeBallInGoal(Fixed64 y, Fixed64 z) const noexcept {
    const Fixed64 r = ball_flight_.ball().radius();
    return math::fx_abs(y) + r <= pitch_.goalHalfWidth() && z + r + r <= pitch_.goalHeight();
}

// Law 1 + Law 10 (mig 5382): the goalposts and crossbar stand on the goal line, round, Law 1's postWidth across (the
// goal line as wide), the posts' inner faces at ±goalHalfWidth and the bar's lower edge at goalHeight. A ball that
// meets them comes off: the frame is three rods (two posts up to the bar's middle, the bar across between them),
// and the ball's centre may not come nearer one than its radius + the rod's. Its speed into the rod is turned back at
// woodwork_restitution (a football on a rigid surface keeps 0.79: Tadrist & Darbois Texier 2017, Table 2, measured
// 0-10 m/s; faster impacts keep less — a shot's bounce is likely a little lively), its speed along it kept. The
// tick's path is checked in 5 cm steps (a 30 m/s shot moves a metre a tick, a rod and the ball are 17 cm deep), the
// first touch then found by halving the step. Before: no frame — a ball half over a post's line counted as a goal.
void World::hitWoodwork(const Vec3& from) {
    FH_BEHAVIOUR(law_woodwork);
    const Fixed64 r = ball_flight_.ball().radius(), pr = pitch_.postWidth() * Fixed64::fromFraction(1, 2);
    if (pr.raw <= 0) return;
    const Fixed64 reach = r + pr, gw = pitch_.goalHalfWidth(), gh = pitch_.goalHeight();
    const Fixed64 px = half_x_ - pr;   // the rods' axis, |x|
    // nowhere near either frame this tick: nothing to do
    const Fixed64 ax0 = math::fx_abs(from.x), ax1 = math::fx_abs(ball_.pos.x);
    const Fixed64 lo = ax0 < ax1 ? ax0 : ax1, hi = ax0 < ax1 ? ax1 : ax0;
    if (hi < px - reach || lo > px + reach) return;
    if (from.z > gh + pr + pr + r && ball_.pos.z > gh + pr + pr + r) return;
    const Vec3 c0{from.x, from.y, from.z + r}, c1{ball_.pos.x, ball_.pos.y, ball_.pos.z + r};   // centres
    const Fixed64 travel = math::length(c1 - c0);
    const Fixed64 step = Fixed64::fromFraction(5, 100);
    int n = static_cast<int>((travel / step).raw >> Fixed64::FRAC_BITS) + 1;
    if (n > 64) n = 64;
    const Fixed64 bar_z = gh + pr, post_y = gw + pr;
    // the nearest point of the frame to a ball centre: on a post (|y| = gw + pr, 0 ≤ z ≤ bar_z) or on the bar (z = bar_z)
    const auto nearest = [&](const Vec3& c) {
        const Fixed64 sx = c.x.raw > 0 ? Fixed64::one() : -Fixed64::one(), sy = c.y.raw > 0 ? Fixed64::one() : -Fixed64::one();
        const Vec3 on_post{sx * px, sy * post_y, c.z < Fixed64::zero() ? Fixed64::zero() : (c.z > bar_z ? bar_z : c.z)};
        const Vec3 on_bar{sx * px, math::fx_abs(c.y) > post_y ? sy * post_y : c.y, bar_z};
        return math::lengthSquared(c - on_post) < math::lengthSquared(c - on_bar) ? on_post : on_bar;
    };
    const auto touching = [&](const Vec3& c) {
        return math::fx_abs(math::fx_abs(c.x) - px) < reach && math::lengthSquared(c - nearest(c)) < reach * reach;
    };
    for (int k = 1; k <= n; ++k) {
        Vec3 c = c0 + (c1 - c0) * Fixed64::fromFraction(k, n);
        if (!touching(c)) continue;
        // the first touch, to a millimetre or so: halve the last step until it is found
        Fixed64 lo_f = Fixed64::fromFraction(k - 1, n), hi_f = Fixed64::fromFraction(k, n);
        for (int it = 0; it < 6; ++it) {
            const Fixed64 mid = (lo_f + hi_f) * Fixed64::fromFraction(1, 2);
            if (touching(c0 + (c1 - c0) * mid)) hi_f = mid; else lo_f = mid;
        }
        c = c0 + (c1 - c0) * hi_f;
        const Vec3 q = nearest(c);
        const Vec3 d = c - q;
        const Fixed64 dl = math::length(d);
        if (dl.raw == 0) continue;
        const Vec3 nrm{d.x / dl, d.y / dl, d.z / dl};
        const Fixed64 vn = math::dot(ball_.vel, nrm);
        if (vn.raw >= 0) continue;   // already going away from it
        ball_.vel = ball_.vel - nrm * (vn * (Fixed64::one() + woodwork_e_));
        const Vec3 out = q + nrm * reach;
        ball_.pos = Vec3{out.x, out.y, out.z - r};
        if (ball_.pos.z.raw < 0) ball_.pos.z = Fixed64::zero();
        ball_.spin = false;
        ++woodwork_hits_;
        if (shot_flight_tick_ == flight_tick_ && woodwork_flight_ != flight_tick_) { ++woodwork_shots_; woodwork_flight_ = flight_tick_; }
        return;
    }
}

// Law 9 + Law 10 (G3.2, the whole ball since G5.2): a goal now; anything else
// stops play and waits for the official.
bool World::crossedLine(std::vector<MatchEvent>& events) {
    const Fixed64 gx = half_x_ + ball_flight_.ball().radius(), gy = half_y_ + ball_flight_.ball().radius();
    if (math::fx_abs(ball_.pos.x) > gx) {
        const std::uint8_t scorer = attackerOfEnd(ball_.pos.x.raw > 0 ? 1 : -1);
        FH_BEHAVIOUR(law_goal_whole_ball);
        if (wholeBallInGoal(ball_.pos.y, ball_.pos.z)) {   // Law 10.1: the whole ball between the posts, under the bar
            ++score_[scorer];
            events.push_back({MatchEventType::Goal, scorer});
            awardKickoff(scorer ^ 1, events);  // conceders restart
            // G5.28: the celebration and the walk back — a real roll (DFL).
            if (ko_dead_hi_.raw > 0) restart_ready_tick_ = clock_.tick() + deadRoll(ko_dead_lo_, ko_dead_hi_, scorer);
            return true;
        }
        ballOut(true);
        return true;
    }
    if (math::fx_abs(ball_.pos.y) > gy) {
        ballOut(false);
        return true;
    }
    return false;
}

void World::ballOut(bool end_line) {
    out_stage_ = 1;
    out_end_line_ = end_line;
    out_crossed_ = Vec2{ball_.pos.x, ball_.pos.y};
    out_tick_ = clock_.tick();
    out_due_tick_ = out_tick_ + officials_.callTicks();
    ball_.pass_to = 0xFF;
    offside_mask_ = 0;
    called_mask_ = 0;
    offside_team_ = 0xFF;
}

// The official's call, then the ball back to its spot (G5.2).
void World::tickBallOut(std::vector<MatchEvent>& events) {
    if (clock_.tick() < out_due_tick_) return;
    if (out_stage_ == 2) {
        ball_ = BallState{};
        ball_.pos = restart_spot_;
        out_stage_ = 0;
        return;
    }
    const bool deflected = deflected_from_ != 0xFF &&
                           clock_.tick() - deflected_tick_ <= officials_.deflectionTicks();
    last_out_ = officials_.judgeOutOfPlay(*this, out_crossed_, out_end_line_, deflected, deflected_at_,
                                          last_touch_team_, deflected_from_);
    if (last_out_.called != last_out_.truth) ++wrong_out_;
    const std::uint8_t last = last_out_.called;
    const std::uint8_t other = last ^ 1;
    Vec3 spot{};
    MatchEventType type = MatchEventType::ThrowIn;
    std::uint8_t award = other;
    std::uint32_t ready = officials_.readyTicksThrow();
    int okind = 0;   // §8.244: 0 throw-in, 1 goal kick, 2 corner
    if (out_end_line_) {
        const Fixed64 end = out_crossed_.x.raw > 0 ? Fixed64::one() : -Fixed64::one();
        const Fixed64 ys = out_crossed_.y.raw >= 0 ? Fixed64::one() : -Fixed64::one();
        const std::uint8_t defenders = defenderOfEnd(out_crossed_.x.raw > 0 ? 1 : -1);
        if (last == defenders) {
            // Law 17: in the corner arc nearest where it went out.
            type = MatchEventType::Corner;
            award = defenders ^ 1;
            ready = officials_.readyTicksCorner();
            okind = 2;
            const Fixed64 in = Fixed64::fromFraction(1, 2);
            spot = Vec3{end * (half_x_ - in), ys * (half_y_ - in), Fixed64::zero()};
        } else {
            // Law 16: anywhere in the goal area; keepers set it on the side
            // it went out.
            type = MatchEventType::GoalKick;
            award = defenders;
            ready = officials_.readyTicksGoalKick();
            okind = 1;
            spot = Vec3{end * (half_x_ - Fixed64::fromInt(5)), ys * Fixed64::fromInt(6), Fixed64::zero()};
        }
    } else {
        // Law 15: where it crossed the touchline.
        const Fixed64 ys = out_crossed_.y.raw >= 0 ? Fixed64::one() : -Fixed64::one();
        spot = Vec3{out_crossed_.x, ys * half_y_, Fixed64::zero()};
    }
    if (out_dead_hi_[okind].raw > 0) ready = deadRoll(out_dead_lo_[okind], out_dead_hi_[okind], static_cast<std::uint8_t>(award + 2 * okind));   // §8.244
    setRestart(type, award, spot, events);
    restart_ready_tick_ = out_tick_ + ready;
    out_stage_ = 2;
    out_due_tick_ = clock_.tick() + officials_.retrieveTicks();
}

// Body block (G4.25; G5.163-G5.165): the ball comes off a man who did not play it — a shot above the capture cap
// (the sweep in tickFreeBall), or their kick that reaches him inside his reaction (§8.271).
// R2 (11/30): a ball he took (ok) or failed to take — named for the technique classifier. A shot's flight and a keeper =
// a save (in a dive or not); the flight of a pass from his own side = a receive; from theirs = an interception. Record only.
void World::recordTouch(SlotIndex slot, bool ok) {
    const bool shot = shot_flight_tick_ == flight_tick_, pass = flight_tick_ == pass_kick_tick_;
    const bool ours = ball_.last_kicker < players_.size() && players_[ball_.last_kicker].team == players_[slot].team;
    ActionRecord r;
    r.slot = static_cast<std::uint8_t>(slot); r.ok = ok; r.from = Vec2{ball_.pos.x, ball_.pos.y};
    if (shot && keeper_[slot]) {
        r.done = Done::KeeperSave; r.dive = players_[slot].dive_ticks > 0;
        // going in? the ball's line carried on to his goal line: between the posts, under the bar (gravity left out — a touch
        // from the line, the drop is centimetres)
        const Fixed64 gx = ownGoalX(players_[slot].team);
        if (ball_.vel.x.raw != 0 && (gx - ball_.pos.x).raw * ball_.vel.x.raw > 0) {
            const Fixed64 t = (gx - ball_.pos.x) / ball_.vel.x;
            const Fixed64 y = ball_.pos.y + ball_.vel.y * t, z = ball_.pos.z + ball_.vel.z * t;
            r.on_target = wholeBallInGoal(y, z);   // Law 10.1
        }
    }
    else if (pass && ours) r.done = Done::Receive;
    // StatsBomb's interception: a pass AIMED at a man, taken before it reached him; an over-hit ball into space picked
    // up is a ball recovery (not named yet)
    else if (pass && !ours && ball_.last_kicker < players_.size() && ball_.pass_to != 0xFF) r.done = Done::Intercept;
    else return;   // a loose ball (a recovery) — not named yet
    action_log_.push_back(r);
}

void World::deflectOffBody(SlotIndex blocker) {
    { ActionRecord r; r.slot = static_cast<std::uint8_t>(blocker); r.done = Done::Block; r.from = Vec2{ball_.pos.x, ball_.pos.y}; action_log_.push_back(r); }   // R2 (record only)
    const Fixed64 n = detNoise(match_seed_, clock_.tick(), blocker, 15);
    // G5.9 (§8.107): off a body the ball goes every way — real
    // blocked passes turned under 45° 26%, back over 135° 31%
    // (StatsBomb PL 2015/16) — so turn_deg either side of straight
    // back; the 60 / 0.3 defaults are G4.25's.
    Fixed64 ang = n * Fixed64::fromFraction(71, 4068) * block_turn_;
    Vec2 v{-ball_.vel.x, -ball_.vel.y};
    block_was_shot_ = flight_tick_ == shot_flight_tick_;   // G5.164: for the harness's BLOCKED SHOTS
    if (block_turn_real_) {
        // G5.163 (§8.269): the turn off the body from where real blocked balls went (StatsBomb PL 2015/16,
        // benchmarks_statsbomb_deflect.py): 0-45 / 45-90 / 90-135 / 135-180° from carrying straight on —
        // a shot 15 / 24 / 28 / 33%, a pass 23 / 20 / 22 / 35%. Straight back ±60° (G4.25) never let a
        // blocked shot go on behind: corners from blocks 0 a team-match (real 1.34; 24% of blocked shots).
        const int kind = flight_tick_ == shot_flight_tick_ ? 0 : 1;
        const Fixed64 u = (n + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        Fixed64 acc{}; int bin = 3;
        for (int b = 0; b < 4; ++b) { acc += block_turn_p_[kind][b]; if (u < acc) { bin = b; break; } }
        const Fixed64 w = (detNoise(match_seed_, clock_.tick(), blocker, 114) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        Fixed64 side = detNoise(match_seed_, clock_.tick(), blocker, 115).raw < 0 ? -Fixed64::one() : Fixed64::one();
        // G5.244 (§8.350): which side of straight on — a coin for a shot; a blocked PASS goes toward the nearer touchline
        // 62 / 60 / 57 / 51% of the time and away from it 24 / 31 / 35 / 38% by the block's m off that line 0-5 / 5-10 /
        // 10-20 / 20+ (StatsBomb PL 15/16, benchmarks_statsbomb_blockzone.py WHICH WAY OFF THE BLOCK) — the leg put out
        // to it comes from inside [concept: jockey-angle, "show him the touchline"]. Rows physics.block.out_*; none = the coin.
        if (kind == 1) {
            const Fixed64 tch = half_y_ - math::fx_abs(ball_.pos.y);
            const Fixed64 po = block_out_[tch < Fixed64::fromInt(5) ? 0 : tch < Fixed64::fromInt(10) ? 1 : tch < Fixed64::fromInt(20) ? 2 : 3];
            if (po.raw > 0) {
                const Fixed64 u2 = (detNoise(match_seed_, clock_.tick(), blocker, 115) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
                const bool out_pos = (ball_.vel.x.raw >= 0) == (ball_.pos.y.raw >= 0);   // +side turns it toward +y when vx > 0
                side = (u2 < po) == out_pos ? Fixed64::one() : -Fixed64::one();
            }
        }
        ang = (Fixed64::fromInt(45 * bin) + Fixed64::fromInt(45) * w) * Fixed64::fromFraction(71, 4068) * side;
        v = Vec2{ball_.vel.x, ball_.vel.y};   // turned from carrying straight on
    }
    const Fixed64 c = math::fx_cos(ang);
    const Fixed64 sn = math::fx_sin(ang);
    Fixed64 keep = block_keep_;
    if (block_turn_real_ && block_unread_ticks_ > 0) {
        // G5.164 (§8.270): an oblique hit — the ball's speed into the body comes back at block.keep (the
        // restitution, G4.25's 0.3), its speed across the body is kept. The drawn turn fixes where it hit:
        // with c2 = cos² of the angle off the body's normal, out = (keep·cos, sin) of the ball's speed, so
        // cos(turn) = (1 − c2 − keep·c2) / √(keep²·c2 + 1 − c2) — solved for c2 (it falls as the turn
        // closes), and the speed kept is √(keep²·c2 + 1 − c2): straight back 0.30, square 0.55, a glance
        // ~0.9. One flat 0.3 sent every block out at 7 m/s: the next touch 10-15 m on, real 7 / 13 / 21.
        Fixed64 lo{}, hi = Fixed64::one();
        const Fixed64 e2 = keep * keep;
        for (int it = 0; it < 24; ++it) {
            const Fixed64 c2 = (lo + hi) * Fixed64::fromFraction(1, 2);
            const Fixed64 sp = math::fx_sqrt(e2 * c2 + Fixed64::one() - c2);
            const Fixed64 ct = (Fixed64::one() - c2 - keep * c2) / sp;
            if (ct > c) lo = c2; else hi = c2;   // still too glancing: hit it squarer
        }
        const Fixed64 c2 = (lo + hi) * Fixed64::fromFraction(1, 2);
        keep = math::fx_sqrt(e2 * c2 + Fixed64::one() - c2);
    }
    ++body_blocks_[players_[blocker].team];
    ball_.spin = false;   // G5.156: only an aimed loft carries backspin
    ball_.vel = Vec3{(v.x * c - v.y * sn) * keep,
                     (v.x * sn + v.y * c) * keep, Fixed64::zero()};
    // G5.164 (§8.270): off the body on the grass, as the bobble is — it kept the height it was struck at with
    // no lift, dropped, and skidded (kBounceSkid) two or three times: a 7 m/s block out of a knee-high shot
    // ran on at 1.8 m/s within 0.7 s.
    if (block_unread_ticks_ > 0) ball_.pos.z = Fixed64::zero();
    ball_.last_kicker = blocker;
    ball_.pass_to = 0xFF;
    flight_tick_ = clock_.tick();
    block_tick_ = clock_.tick();   // G5.164: nobody has read where it went yet
    ball_.kicker_lockout = kBobbleLockoutTicks;
    ball_.kick_alive = kKickAliveTicks;
    touchedBy(players_[blocker].team, true, 5);
    if (offside_team_ != 0xFF &&
        players_[blocker].team != offside_team_) {
        offside_mask_ = 0;
        called_mask_ = 0;
        offside_team_ = 0xFF;
    }
}

void World::configureAerial(const ModelParams& p) {
    aerial_radius_ = p.fixed("physics.aerial.radius_m", 0);
    aerial_min_z_ = p.fixed("physics.aerial.min_z_m", 1000);
    aerial_duel_slope_ = p.fixed("physics.aerial.duel_slope", 600);
    aerial_goal_range_ = p.fixed("physics.aerial.goal_range_m", 14000);
    aerial_own_range_ = p.fixed("physics.aerial.own_range_m", 35000);
    aerial_goal_speed_ = p.fixed("physics.aerial.goal_speed_mps", 14000);
    aerial_clear_speed_ = p.fixed("physics.aerial.clear_speed_mps", 16000);
    aerial_nod_keep_ = p.fixed("physics.aerial.nod_keep", 500);
    aerial_goal_err_ = p.fixed("physics.aerial.goal_err_deg", 45000);
    aerial_goal_err_duel_ = p.fixed("physics.aerial.goal_err_duel_deg", 80000);
    aerial_clear_err_ = p.fixed("physics.aerial.clear_err_deg", 40000);
    keeper_parry_share_ = p.fixed("physics.keeper.parry_share", 0);   // G5.192 (§8.298), 0 = off
    keeper_parry_out_ = p.fixed("physics.keeper.parry_out_share", 380);
    // G5.180 (§8.286): real headed clearances (StatsBomb PL 15/16, benchmarks_statsbomb_clearcorner.py) go behind for a corner
    // 16% from inside the 6 m (box's width), 5% at 6-18 m; wide 11 / 3. Ours never did: the header went radially away from
    // the goal's centre (± clear_err), so from wide it ran at the touchline (throw-in 83-96% v 37-50% of real clearances).
    aerial_clear_up_ = p.fixed("physics.aerial.clear_up", 0);   // 0 = radial (kept), 1 = straight upfield. 0.5 / 0.65 / 0.8 → throw-in from wide 64-69 / 49-67 / 20-35% (real 42-48) but throw-ins 20.1 → 15.2 (23.1): our wide headers in our half run 5x real — not taken
    {   static const int kB[2][2] = {{160, 110}, {50, 30}};
        for (int a = 0; a < 2; ++a) for (int w = 0; w < 2; ++w)
            aerial_clear_behind_[a][w] = p.fixed(std::string("physics.aerial.clear_behind_") + (a ? "18" : "6") + (w ? "_wide" : "_inside"), kB[a][w]); }
    // G5.181 (§8.287): a header is a headed pass to a mate at the real share by spot (StatsBomb PL 15/16,
    // benchmarks_statsbomb_headers.py: headed passes / headers 0-6 / 6-18 / 18-35 / 35-52 / 52+ m off his own line, inside / wide
    // the box's width). Ours were all clearances inside 35 m and an unaimed nod beyond (next owner ours 31-38% v completed 52-57%).
    {   static const int kP[5][2] = {{30, 240}, {146, 462}, {616, 620}, {727, 700}, {971, 911}};
        static const char* const kN[5] = {"6", "18", "35", "52", "far"};
        for (int a = 0; a < 5; ++a) for (int w = 0; w < 2; ++w)
            aerial_pass_share_[a][w] = p.fixed(std::string("physics.aerial.pass_share_") + kN[a] + (w ? "_wide" : "_inside"), kP[a][w]); }
    aerial_pass_err_ = p.fixed("physics.aerial.pass_err_deg", 10000);
    aerial_pass_err_duel_ = p.fixed("physics.aerial.pass_err_duel_deg", 20000);   // won under a challenge
    aerial_clear_range_ = p.fixed("physics.aerial.clear_range_m", 52500);   // a header not passed is a clearance this far out (real 27-30% at 35-52 m), not a nod
    aerial_pass_reach_ = p.fixed("physics.aerial.pass_reach", 1100);   // horizontal speed = reach × √(d g): a 2:1 loft's range, lifted for drag
    clear_err_ = p.fixed("physics.kick.clear_err_deg", 0);
    block_turn_ = p.fixed("physics.block.turn_deg", 60000);
    block_keep_ = p.fixed("physics.block.keep", 300);
    { static const char* kB[4] = {"0", "5", "10", "20"}; for (int b = 0; b < 4; ++b) block_out_[b] = p.fixed((std::string("physics.block.out_") + kB[b]).c_str(), 0); }
    react_reach_ = p.fixed("physics.ball.react_reach", 1000).raw > 0;   // G5.165 (§8.271)
    react_body_m_ = p.fixed("physics.ball.react_body_m", 0);   // G5.200 (§8.306), 0 = kPlayerRadius
    block_unread_ticks_ = static_cast<std::uint64_t>(std::max<std::int64_t>(0, p.milli("physics.block.unread_s", 500) * 30 / 1000));   // G5.164 (§8.270)
    {   // G5.163 (§8.269): StatsBomb PL 2015/16 blocked shots / passes, the turn's bins (permille)
        block_turn_real_ = p.fixed("physics.block.turn_real", 1000).raw > 0;
        static const int kP[2][4] = {{151, 242, 282, 325}, {229, 200, 217, 354}};
        static const char* const kK[2] = {"shot", "pass"};
        for (int k = 0; k < 2; ++k)
            for (int b = 0; b < 4; ++b)
                block_turn_p_[k][b] = p.fixed(std::string("physics.block.turn_") + kK[k] + "_" + std::to_string(b * 45), kP[k][b]);
    }
}

void World::configureTempo(const ModelParams& p) {
    // G5.37 (§8.135): how far from his body a keeper takes the ball (m), fitted
    // to the real save curve (StatsBomb PL 2015/16 freeze frames); 1.2 = the old constant.
    keeper_reach_ = p.fixed("physics.keeper.reach_m", 1200);
    keeper_shot_reach_ = p.fixed("physics.keeper.shot_reach_m", 0);   // 0 = his full reach
    keeper_shots_only_ = p.integer("physics.keeper.shots_only", 0) != 0;   // 12/01: only a shot is a shot (see the touch)
    // 12/01: how high a keeper takes a ball with his hands. No row = kKeeperReachZ (2.2 m, a chest height, as before).
    keeper_catch_z_ = p.fixed("physics.keeper.catch_z_m", 0);
    hold_under1_ = p.fixed("physics.tempo.hold_under1", 0);
    hold_under2_ = p.fixed("physics.tempo.hold_under2", 0);
    hold_under4_ = p.fixed("physics.tempo.hold_under4", 0);
    hold_press_m_ = p.fixed("physics.tempo.press_m", 2500);
    cut_share_ = p.fixed("physics.tempo.cut_share", 0);
    cut_share_box_ = p.fixed("physics.tempo.cut_share_box", 0);   // G5.11
    box_reach_m_ = p.fixed("physics.tempo.box_reach_m", 0);       // G5.11
    stretch_m_ = p.fixed("physics.tempo.stretch_m", 0);
    control_r_ = p.fixed("physics.ball.reach_m", 900);   // §8.246: an outfielder's reach to a ground ball [FH; fit: ground passes out, completion]
    carry_share_ = p.fixed("physics.tempo.carry_share", 0);
    {   // G5.258 (§8.364): the dribble touch with a man on him — per touch, by where he stands; 0 = off
        static const char* const kAng[3] = {"front", "side", "behind"};
        press_err_on_ = false;
        for (int a = 0; a < 3; ++a) { press_err_[a] = p.fixed(std::string("physics.dribble.press_err_") + kAng[a], 0); press_err_on_ = press_err_on_ || press_err_[a].raw > 0; }
        press_err_m_ = p.fixed("physics.dribble.press_err_m", 1500);
        press_err_rad_ = p.fixed("physics.dribble.press_err_deg", 70000) * Fixed64::fromFraction(314159, 100000) / Fixed64::fromInt(180);
        press_err_heavy_ = p.fixed("physics.dribble.press_err_heavy", 1800);
        press_err_min_ = p.fixed("physics.dribble.press_err_min_mps", 4000);
    }
    {   // G5.259 (§8.365): a man within nick_m takes it off the carrier's feet, a rate a second by where he stands; 0 = off
        static const char* const kAng[3] = {"front", "side", "behind"};
        nick_on_ = false;
        for (int a = 0; a < 3; ++a) { nick_[a] = p.fixed(std::string("physics.steal.nick_") + kAng[a] + "_per_s", 0); nick_on_ = nick_on_ || nick_[a].raw > 0; }
        nick_m_ = p.fixed("physics.steal.nick_m", 1500);
    }
    steal_front_ticks_ = static_cast<int>(p.fixed("physics.steal.front_ticks", 0).raw >> math::Fixed64::FRAC_BITS);   // G5.260 trial: 0 = kStealTicks
    tackle_clean_ = p.fixed("physics.tackle.clean", 700);   // G5.261 (§8.367): no row = 0.70, as G4.24
    tackle_poke_ = p.fixed("physics.tackle.poke_mps", 6000);
    tackle_away_ = p.fixed("physics.tackle.poke_away", 0);
    tackle_no_touch_ = p.fixed("physics.tackle.recover_no_touch", 0).raw > 0;
    dead_pace_ = p.fixed("physics.dead.pace_mps", 0);   // G5.263 (§8.369): 0 = off
    carry_pace_on_ = p.fixed("physics.tempo.carry_pace", 0).raw > 0;   // G5.131 (§8.232) trial, not shipped: 1000 = on
    carry_pace_free_m_ = p.fixed("physics.tempo.carry_pace_free_m", 0);   // §8.239: 0 = the governor holds pressed too
    carry_pace_pooled_ = p.fixed("physics.tempo.carry_pace", 0) >= Fixed64::fromInt(2);   // §8.239: 2 = one draw from the pooled real spread, not by his receipt band
    carry_pace_gain_ = p.fixed("physics.tempo.carry_pace_gain", 4000);
    carry_pace_own3_ = p.fixed("physics.tempo.carry_pace_own3", 1000);       // G5.225 (§8.331)
    carry_pace_own_mid_ = p.fixed("physics.tempo.carry_pace_own_mid", 1000);
    hold_on_ = hold_under1_.raw > 0 && hold_under2_ > hold_under1_ && hold_under4_ > hold_under2_;
    one_touch_first_ = p.fixed("physics.tempo.one_touch_first", 1000).raw > 0;   // G5.126 (§8.227)
    hold_one_ = p.fixed("physics.tempo.hold_one_touch", 0);        // G5.18 (§8.115)
    hold_p_one_ = p.fixed("physics.tempo.hold_pressed_one_touch", 0);
    hold_p_under1_ = p.fixed("physics.tempo.hold_pressed_under1", 0);
    hold_p_under2_ = p.fixed("physics.tempo.hold_pressed_under2", 0);
    hold_p_under4_ = p.fixed("physics.tempo.hold_pressed_under4", 0);
    hold_pressed_m_ = p.fixed("physics.tempo.hold_pressed_m", 0);
    hold_strict_ = p.integer("physics.tempo.hold_strict", 0);
    free_hold_m_ = p.fixed("physics.tempo.free_hold_m", 0);          // G5.190 (§8.296), 0 = off
    free_hold_own_m_ = p.fixed("physics.tempo.free_hold_own_m", 52500);
    free_hold_max_s_ = p.fixed("physics.tempo.free_hold_max_s", 3000);
    for (int i = 0; i < 5; ++i) free_hold_q_[i] = p.fixed("physics.tempo.free_hold_q" + std::to_string(i) + "_m", 0);   // G5.191 (§8.297)
}

void World::configureDribble(const ModelParams& p) {
    dribble_on_ = p.fixed("physics.dribble.on", 1000).raw > 0;
    static const int kT[8] = {30, 30, 230, 350, 410, 490, 550, 600}, kP[8] = {450, 570, 620, 720, 790, 820, 880, 950},
                     kQ[8] = {210, 210, 180, 130, 90, 50, 20, 70};
    for (int b = 0; b < 8; ++b) {
        dribble_press_[b] = p.fixed("physics.dribble.press_" + std::to_string(b), kQ[b]);
        dribble_touch_[b] = p.fixed("physics.dribble.touch_" + std::to_string(b), kT[b]);
        dribble_peak_[b] = p.fixed("physics.dribble.peak_" + std::to_string(b), kP[b]);
    }
}

void World::configureFouls(const ModelParams& p) {
    // StatsBomb PL 2015/16 (sb_fouls, §8.126): of a team's challenges on the man on
    // the ball in its own third / the middle / their third, the share that are fouls.
    foul_p_[0] = p.fixed("physics.foul.p_own_third", 213);
    foul_p_[1] = p.fixed("physics.foul.p_middle_third", 462);
    foul_p_[2] = p.fixed("physics.foul.p_their_third", 579);
    foul_adv_ = p.fixed("physics.foul.advantage", 138);    // 1.73 of 12.52 fouls played on
    // G5.40 (Law 14): in his own penalty area 7.6% of his challenges are fouls —
    // 0.13 a team-match of 1.61 tackle duels + fouls (benchmarks_statsbomb_penalties.py).
    foul_p_area_ = p.fixed("physics.foul.p_own_area", 76);
    // Law 12.4 (mig 5384): of fouls, the share cautioned (the second caution of a match included) and sent off
    // straight (StatsBomb PL 15/16: 1,040 and 29 of 9,512). Defaults are the real numbers; rows override.
    card_yellow_p_ = p.fixed("physics.foul.p_caution", 109);
    card_red_p_ = p.fixed("physics.foul.p_sending_off", 3);
    players_min_ = static_cast<int>(p.integer("law.3.players_min", 7));
    // DFL (benchmarks_tracking_dead.py): seconds dead, p25 - p75.
    fk_dead_lo_ = p.fixed("physics.restart.free_kick_dead_p25_s", 20500);
    fk_dead_hi_ = p.fixed("physics.restart.free_kick_dead_p75_s", 43000);
    ko_dead_lo_ = p.fixed("physics.restart.goal_kickoff_dead_p25_s", 35700);
    ko_dead_hi_ = p.fixed("physics.restart.goal_kickoff_dead_p75_s", 76100);
    // G5.140 (§8.244): out of play the same way — the restart may be taken after a roll from the ball
    // going out, not the officials' earliest (8.4 / 21.8 / 21.2 s, about the lower quartile, so every
    // one went at about the fastest real time). DFL dead time p25-p75 (throw-in 8.1-19.2 s, goal kick
    // 17.1-30.5, corner 28.4-35.6) less the taker's own 1.3-2.4 s to the ball after it (fitted, 3 seeds
    // x 8: as played the medians land on DFL's 13.8 / 23.2 / 32.8). A p75 of 0 = the officials' earliest.
    kickoff_m_ = p.fixed("law.8.kickoff_distance_m", 9150);   // Law 8.1 (mig 5380)
    woodwork_e_ = p.fixed("physics.ball.woodwork_restitution", 790);   // mig 5382 (Tadrist & Darbois Texier 2017)
    // G5.146 (§8.250): the referee's stoppages and the added time for them.
    {
        const Fixed64 per_min = p.fixed("physics.stoppage.per_min_in_play", 304);   // 16 a match / 52.7 min (DFL 'other')
        stop_per_tick_ = per_min / Fixed64::fromInt(60 * kTickRate);
        // DFL 'other' p25 / median / p75 9.9 / 18.4 / 35.6 s, skewed: a flat roll between the quartiles put the median at
        // 22.8 + the taker's walk. 5-24 s puts the median as played on 18.4 (the tails narrower than real).
        stop_lo_ = p.fixed("physics.stoppage.dead_lo_s", 5000);
        stop_hi_ = p.fixed("physics.stoppage.dead_hi_s", 24000);
        added_share_ = p.fixed("physics.stoppage.added_share", 730);   // [FH] 5.5 min added of 7.5 lost: DFL's 95.5-min match
    }
    static const char* kOut[3] = {"throw_in", "goal_kick", "corner"};
    static const int kOutLo[3] = {5700, 15800, 26900}, kOutHi[3] = {16800, 29200, 34100};
    for (int i = 0; i < 3; ++i) {
        out_dead_lo_[i] = p.fixed(std::string("physics.restart.") + kOut[i] + "_dead_p25_s", kOutLo[i]);
        out_dead_hi_[i] = p.fixed(std::string("physics.restart.") + kOut[i] + "_dead_p75_s", kOutHi[i]);
    }
}

// G5.146 (§8.250, Laws 5 and 8): the referee stops play — an injury, a stoppage the restarts don't name —
// at DFL's rate for dead spells ended by none of the named restarts ('other': 8.0 a team-match, 16 a match
// over 52.7 min in play), dead for a roll between that kind's p25 and p75 (9.9-35.6 s), then a drop ball to
// the dropped ball of Law 8.2 (mig 5380), where the ball was when play stopped: inside a penalty area → for that
// area's keeper; outside → for one player of the side that had it (the carrier himself), and with the ball free
// (who would have won it not determined) the side that last touched it, its nearest outfielder. Everyone else 4 m
// off (Brain). Its dead time counts as time lost to the half's added time.
void World::tickStoppage(std::vector<MatchEvent>& events) {
    if (restart_team_ != 0xFF || out_stage_ != 0) {
        if (half_length_ticks_ != 0 && restart_kind_ == MatchEventType::DropBall && restart_team_ != 0xFF) ++lost_ticks_;
        return;
    }
    if (stop_per_tick_.raw <= 0) return;
    const Fixed64 u = (detNoise(match_seed_, clock_.tick(), 0, 71) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    if (u >= stop_per_tick_) return;
    const Vec2 at{ball_.pos.x, ball_.pos.y};
    std::uint8_t team = ball_.owner ? players_[*ball_.owner].team : (last_touch_team_ < 2 ? last_touch_team_ : 0);
    SlotIndex who = ball_.owner ? *ball_.owner : static_cast<SlotIndex>(0xFF);
    for (std::uint8_t d = 0; d < 2; ++d) {   // team d defends the end it does not attack
        if (!pitch_.inPenaltyArea(at.x, at.y, -attackSign(d))) continue;
        for (SlotIndex i = 0; i < players_.size(); ++i)
            if (keeper_[i] && !sent_off_[i] && players_[i].team == d) {
                FH_BEHAVIOUR(law_dropped_ball_keeper);
                who = i; team = d;
                break;
            }
    }
    if (who == 0xFF) {
        Fixed64 bd{};
        for (SlotIndex i = 0; i < players_.size(); ++i) {
            if (sent_off_[i]) continue;
            if (players_[i].team != team || keeper_[i]) continue;
            const Fixed64 d = math::lengthSquared(Vec2{players_[i].pos.x - at.x, players_[i].pos.y - at.y});
            if (who == 0xFF || d < bd) { who = i; bd = d; }
        }
    }
    awardRestart(MatchEventType::DropBall, team, Vec3{at.x, at.y, Fixed64::zero()}, events);
    drop_for_ = who;
    restart_ready_tick_ = clock_.tick() + deadRoll(stop_lo_, stop_hi_, 14);
}

std::uint32_t World::deadRoll(Fixed64 lo, Fixed64 hi, std::uint8_t salt) const {
    const Fixed64 u = (detNoise(match_seed_, clock_.tick(), salt, 61) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    const Fixed64 s = lo + (hi - lo) * u;
    return static_cast<std::uint32_t>((s * Fixed64::fromInt(kTickRate)).raw >> Fixed64::FRAC_BITS);
}

Fixed64 World::passArrive(Fixed64 d) const {
    const Fixed64 lo = Fixed64::fromInt(5);
    Fixed64 v;
    if (arrive_short_ >= kPassArriveSpeed || d >= arrive_full_m_ || arrive_full_m_ <= lo) v = kPassArriveSpeed;
    else if (d <= lo) v = arrive_short_;
    else v = arrive_short_ + (kPassArriveSpeed - arrive_short_) * (d - lo) / (arrive_full_m_ - lo);
    return arrive_x_.raw == Fixed64::one().raw ? v : v * arrive_x_;
}

Fixed64 World::passSpeed(Fixed64 d) const {
    const Fixed64 v = passArrive(d) + (Fixed64::one() - kBallRollDecayPerTick) * Fixed64::fromInt(30) * d;
    const Fixed64 cap = Fixed64::fromInt(20);
    return v > cap ? cap : v;
}

int World::loftLevel(SlotIndex kicker) const {
    if (!ball_flight_.spread()) return BallFlight::kMid;
    const Fixed64 u = (detNoise(match_seed_, owned_at_tick_, kicker, 113) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
    const std::int64_t l = (u * Fixed64::fromInt(BallFlight::kLevels)).raw >> Fixed64::FRAC_BITS;
    return l < 0 ? 0 : l >= BallFlight::kLevels ? BallFlight::kLevels - 1 : static_cast<int>(l);
}

// G5.3: the nearest man of each team under a ball at head height. Both there:
// a duel. One alone heads it only above his chest and only where a header is
// a decision: at their goal, or away from his own.
int World::aerialWinner(bool& duel) const {
    if (aerial_radius_.raw == 0 || ball_.owner || restart_team_ != 0xFF) return -1;
    if (ball_.pos.z < aerial_min_z_ || ball_.vel.z.raw >= 0) return -1;   // it's coming down
    int who[2] = {-1, -1};
    Fixed64 bd[2] = {};
    const Fixed64 rr = aerial_radius_ * aerial_radius_;
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        if (sent_off_[i]) continue;
        if (keeper_[i] || (ball_.kicker_lockout > 0 && i == ball_.last_kicker)) continue;
        if (ball_.pos.z > bodies_[i].headReach()) continue;   // over his head
        const Vec2 d{players_[i].pos.x - ball_.pos.x, players_[i].pos.y - ball_.pos.y};
        const Fixed64 q = math::lengthSquared(d);
        if (q > rr) continue;
        const int t = players_[i].team;
        if (who[t] < 0 || q < bd[t]) { who[t] = i; bd[t] = q; }
    }
    if (who[0] >= 0 && who[1] >= 0) {
        duel = true;
        const Fixed64 r = detNoise(match_seed_, clock_.tick(), static_cast<SlotIndex>(who[0]), 21);
        // 50-50 between equals; each point of his aerial share over the
        // other man's is duel_slope points of chance, capped short of sure.
        Fixed64 pct = Fixed64::fromInt(50) +
                      (bodies_[who[0]].aerial() - bodies_[who[1]].aerial()) * aerial_duel_slope_;
        if (pct < Fixed64::fromInt(5)) pct = Fixed64::fromInt(5);
        if (pct > Fixed64::fromInt(95)) pct = Fixed64::fromInt(95);
        const int w = (r + Fixed64::one()) * Fixed64::fromInt(50) < pct ? who[0] : who[1];
        duel_loser_ = static_cast<std::uint8_t>(w == who[0] ? who[1] : who[0]);
        return w;
    }
    const int lone = who[0] >= 0 ? who[0] : who[1];
    if (lone < 0 || ball_.pos.z <= kOutfieldReachZ) return -1;
    return (headRangeOfGoal(players_[lone].team) || headRangeOfOwn(players_[lone].team)) ? lone : -1;
}

// G5.3: straight-line distance to the goal he attacks; depth alone had a man
// on the touchline heading "at goal".
bool World::headRangeOfGoal(std::uint8_t team) const {
    const Fixed64 sg = attackDir(team);
    const Vec2 d{sg * half_x_ - ball_.pos.x, ball_.pos.y};
    return math::lengthSquared(d) <= aerial_goal_range_ * aerial_goal_range_;
}
bool World::headRangeOfOwn(std::uint8_t team) const {
    const Fixed64 sg = attackDir(team);
    return half_x_ + ball_.pos.x * sg <= aerial_own_range_;
}

// techniques 202 header-attacking, 240 def-header-clear (G5.3).
void World::headIt(SlotIndex slot, bool duel) {
    if (duel) ++aerial_duels_; else ++aerial_lone_;
    const auto& p = players_[slot];
    const Fixed64 sg = attackDir(p.team);
    const Fixed64 n = detNoise(match_seed_, clock_.tick(), slot, 22);
    const Fixed64 rad = Fixed64::fromFraction(71, 4068);
    Vec2 dir{};
    Fixed64 speed{}, err{}, up{};
    bool glance = false;   // G5.180: aimed wide of the post — no error swing (it would turn it into the goal)
    std::uint8_t pass_to = 0xFF;
    // G5.181 (§8.287): outside shooting range, at the real share by spot, a headed pass to a mate — 5-25 m off, the one with
    // the most room (to 8 m), nearest 14 m (real median 12-15), forward first (real 72-88% forward). No mate → as before.
    if (!headRangeOfGoal(p.team)) {
        const Fixed64 own = half_x_ + ball_.pos.x * sg;
        const int a = own < Fixed64::fromInt(6) ? 0 : own < Fixed64::fromInt(18) ? 1 : own < Fixed64::fromInt(35) ? 2 : own < half_x_ ? 3 : 4;
        const int wd = math::fx_abs(ball_.pos.y) < pitch_.penaltyAreaHalfWidth() ? 0 : 1;
        const Fixed64 u = (detNoise(match_seed_, clock_.tick(), slot, 25) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        if (u < aerial_pass_share_[a][wd]) {
            Fixed64 best = Fixed64::fromInt(-1000);
            const Vec2 bp{ball_.pos.x, ball_.pos.y};
            for (SlotIndex j = 0; j < players_.size(); ++j) {
                if (sent_off_[j]) continue;
                if (j == slot || players_[j].team != p.team || keeper_[j]) continue;
                const Vec2 d{players_[j].pos.x - bp.x, players_[j].pos.y - bp.y};
                const Fixed64 dist = math::length(d);
                if (dist < Fixed64::fromInt(5) || dist > Fixed64::fromInt(25)) continue;
                Fixed64 room = Fixed64::fromInt(8);
                for (SlotIndex o = 0; o < players_.size(); ++o) {
                    if (sent_off_[o]) continue;
                    if (players_[o].team == p.team) continue;
                    const Fixed64 r = math::length(Vec2{players_[o].pos.x - players_[j].pos.x, players_[o].pos.y - players_[j].pos.y});
                    if (r < room) room = r;
                }
                const Fixed64 score = room - math::fx_abs(dist - Fixed64::fromInt(14)) * Fixed64::fromFraction(1, 4)
                                    + (d.x * sg > Fixed64::zero() ? Fixed64::fromInt(3) : Fixed64::zero());
                if (score > best) { best = score; pass_to = static_cast<std::uint8_t>(j); }
            }
        }
    }
    if (pass_to != 0xFF) {
        const Vec2 d{players_[pass_to].pos.x - ball_.pos.x, players_[pass_to].pos.y - ball_.pos.y};
        dir = math::normalized(d);
        speed = aerial_pass_reach_ * math::fx_sqrt(math::length(d) * kGravity);
        err = duel ? aerial_pass_err_duel_ : aerial_pass_err_;
        up = speed * kLoftLaunchRatio;
        ++headers_pass_[p.team];
    } else if (headRangeOfGoal(p.team)) {
        dir = math::normalized(Vec2{sg * half_x_ - ball_.pos.x, -ball_.pos.y});
        speed = aerial_goal_speed_;
        err = duel ? aerial_goal_err_duel_ : aerial_goal_err_;
        up = Fixed64::zero();
        ++headers_at_goal_[p.team];
        strike_at_goal_ = true;   // 12/01: a header at goal is a strike (physics.keeper.shots_only)
    } else if (headRangeOfOwn(p.team) || half_x_ + ball_.pos.x * sg < aerial_clear_range_) {
        dir = math::normalized(Vec2{ball_.pos.x + sg * half_x_, ball_.pos.y});
        // G5.180 (§8.286): pulled upfield by clear_up; and inside his 18 m, at the real share, glanced behind — at the goal
        // line wide of the post (3.66 + 1-13 m out), his side of the goal — a corner.
        if (aerial_clear_up_.raw > 0) dir = math::normalized(Vec2{dir.x * (Fixed64::one() - aerial_clear_up_) + sg * aerial_clear_up_, dir.y * (Fixed64::one() - aerial_clear_up_)});
        const Fixed64 own = half_x_ + ball_.pos.x * sg;
        if (own < Fixed64::fromInt(18)) {
            const int a = own < Fixed64::fromInt(6) ? 0 : 1, wd = math::fx_abs(ball_.pos.y) < pitch_.penaltyAreaHalfWidth() ? 0 : 1;
            const Fixed64 u = (detNoise(match_seed_, clock_.tick(), slot, 23) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
            if (u < aerial_clear_behind_[a][wd]) {
                const Fixed64 u2 = (detNoise(match_seed_, clock_.tick(), slot, 24) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
                const Fixed64 side = ball_.pos.y.raw >= 0 ? Fixed64::one() : -Fixed64::one();
                const Vec2 at{-sg * half_x_ - sg * Fixed64::one(), side * (pitch_.goalHalfWidth() + Fixed64::one() + Fixed64::fromInt(12) * u2)};
                dir = math::normalized(Vec2{at.x - ball_.pos.x, at.y - ball_.pos.y});
                glance = true;
            }
        }
        speed = aerial_clear_speed_;
        err = glance ? Fixed64::zero() : aerial_clear_err_;
        up = speed * kLoftLaunchRatio;
        ++headers_clear_[p.team];
    } else {
        dir = math::normalized(Vec2{ball_.vel.x, ball_.vel.y});
        speed = math::length(Vec2{ball_.vel.x, ball_.vel.y}) * aerial_nod_keep_;
        err = aerial_clear_err_;
    }
    {   // R2: the header he just won, for the technique classifier (record only)
        ActionRecord r;
        r.slot = static_cast<std::uint8_t>(slot); r.duel = duel; r.glance = glance;
        if (duel) r.beaten = duel_loser_;
        r.done = pass_to != 0xFF ? Done::HeadPass : headRangeOfGoal(p.team) ? Done::HeadGoal
               : (headRangeOfOwn(p.team) || half_x_ + ball_.pos.x * sg < aerial_clear_range_) ? Done::HeadClear : Done::HeadNod;
        r.from = Vec2{ball_.pos.x, ball_.pos.y}; r.speed = speed; r.rise = up;
        action_log_.push_back(r);
    }
    const Fixed64 ang = n * rad * err;
    const Fixed64 c = math::fx_cos(ang), sn = math::fx_sin(ang);
    ball_.spin = false;   // G5.156: only an aimed loft carries backspin
    ball_.vel = Vec3{(dir.x * c - dir.y * sn) * speed, (dir.x * sn + dir.y * c) * speed, up};
    if (pass_to != 0xFF || !headRangeOfGoal(p.team)) strike_at_goal_ = false;   // 12/01: any other header is not a strike
    ball_.last_kicker = slot;
    ball_.pass_to = pass_to;
    ball_.kicker_lockout = kBobbleLockoutTicks;
    ball_.kick_alive = kKickAliveTicks;
    flight_tick_ = clock_.tick();
    touchedBy(p.team, duel, 6);
}

void World::touchedBy(std::uint8_t team, bool deflection, std::uint8_t kind) {
    penalty_open_ = false;   // Law 7.4: played by anyone after the kick (the kick itself opens it after this)
    if (deflection && team != last_touch_team_) {
        deflected_kind_ = kind;
        deflected_team_ = team;
        deflected_from_ = last_touch_team_;
        deflected_at_ = Vec2{ball_.pos.x, ball_.pos.y};
        deflected_tick_ = clock_.tick();
    } else if (!deflection) {
        deflected_from_ = 0xFF;   // a clean touch: nothing to misread
    }
    last_touch_team_ = team;
}

// G4.92: his control touch — control_settle_ms + per m/s the ball came in
// at, his first_touch already in his level; 0 at the perfect level.
void World::settleControl(SlotIndex slot, Fixed64 speed) {
    if (hold_on_) {
        // G5.4: draw his time on the ball from the real spread: under 1 s,
        // 1-2, 2-4, then 4-8 s, flat inside each (StatsBomb PL 2015/16,
        // Ball Receipt to Pass; the flat slices are [FH]).
        const Fixed64 u = (detNoise(match_seed_, clock_.tick(), slot, 23) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        // G5.18 (§8.115): pressed at the receipt (a man within hold_pressed_m),
        // the pressed curve (StatsBomb PL 15/16 under_pressure receipts: 43.6%
        // one-touch, mean 1.11 s v 1.53 free); a one-touch slice is no hold.
        Fixed64 one = hold_one_, u1 = hold_under1_, u2 = hold_under2_, u4 = hold_under4_;
        if (hold_pressed_m_.raw > 0 && hold_p_under1_.raw > 0) {
            bool pressed = false;
            const auto& me = players_[slot];
            for (SlotIndex i = 0; i < players_.size() && !pressed; ++i)
                if (!sent_off_[i] && players_[i].team != me.team &&
                    math::lengthSquared(Vec2{players_[i].pos.x - me.pos.x, players_[i].pos.y - me.pos.y}) < hold_pressed_m_ * hold_pressed_m_)
                    pressed = true;
            if (pressed) { one = hold_p_one_; u1 = hold_p_under1_; u2 = hold_p_under2_; u4 = hold_p_under4_; }
        }
        Fixed64 s;
        if (one.raw > 0 && u < one) { s = Fixed64::zero(); one_touch_slot_ = slot; one_touch_at_ = owned_at_tick_; }   // G5.126: first time
        else if (u < u1) s = one.raw > 0 ? Fixed64::fromFraction(3, 10) + Fixed64::fromFraction(7, 10) * (u - one) / (u1 - one) : u / u1;
        else if (u < u2) s = Fixed64::one() + (u - u1) / (u2 - u1);
        else if (u < u4) s = Fixed64::fromInt(2) + Fixed64::fromInt(2) * (u - u2) / (u4 - u2);
        else s = Fixed64::fromInt(4) + Fixed64::fromInt(4) * (u - u4) / (Fixed64::one() - u4);
        hold_until_tick_ = clock_.tick() + static_cast<std::uint64_t>((s * Fixed64::fromInt(kTickRate)).raw >> Fixed64::FRAC_BITS);
    }
    carry_pace_ = Fixed64::zero();
    if (carry_pace_on_ && !keeper_[slot]) {
        // G5.131 (§8.232): his pace for the spell. Real men on the ball mostly keep the pace they got it
        // at — settled (1 s+ in) 2.79 / 3.72 / 4.62 m/s for 0-2 / 2-4 / 4+ — and spread wide around it;
        // ours all ran at the full dribble share (45% of settled frames 5+ m/s v 26%). One draw from the
        // real spread for his band (DFL 7 matches 2022/23, benchmarks_tracking_spellpace.py, spells 1.6 s+,
        // 2234; permille by 0.5 m/s band, 7+ = 7-8; flat inside a band [FH]). Real bands by the first
        // 0.4 s, ours by his speed at the receipt [FH].
        static constexpr int kPace[3][15] = {
            {18, 56, 126, 126, 135, 118, 115, 100, 85, 61, 37, 15, 7, 1, 1},
            {1, 27, 60, 67, 81, 98, 105, 105, 131, 120, 82, 67, 29, 10, 17},
            {2, 7, 20, 49, 49, 68, 83, 65, 115, 105, 114, 101, 70, 77, 76}};
        const auto& me = players_[slot];
        const Fixed64 v = math::length(Vec2{me.vel.x, me.vel.y});
        // §8.239: pooled — every real spell 1.6 s+ (benchmarks_tracking_spellpace.py "per spell", permille).
        // By his receipt band the slow row was over-drawn: 58-60% of our spells start under 2 m/s (41).
        static constexpr int kPacePooled[15] = {8, 34, 77, 86, 95, 99, 103, 93, 108, 92, 72, 54, 30, 23, 25};
        const int eb = carry_pace_pooled_ ? 3 : v < Fixed64::fromInt(2) ? 0 : v < Fixed64::fromInt(4) ? 1 : 2;
        const int* row = eb == 3 ? kPacePooled : kPace[eb];
        int tot = 0; for (int q = 0; q < 15; ++q) tot += row[q];
        const Fixed64 u = (detNoise(match_seed_, clock_.tick(), slot, 77) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        Fixed64 acc{}; int q = 0;
        for (; q < 14; ++q) { const Fixed64 w = Fixed64::fromFraction(row[q], tot); if (u < acc + w) break; acc += w; }
        const Fixed64 w = Fixed64::fromFraction(row[q], tot);
        const Fixed64 in = w.raw > 0 ? (u - acc) / w : Fixed64::fromFraction(1, 2);
        carry_pace_ = (Fixed64::fromInt(q) + (in < Fixed64::one() ? in : Fixed64::one())) * Fixed64::fromFraction(1, 2);
    }
    const PlayerSkill& cl = skillOf(slot);
    if (cl.control_settle_ms <= 0) { control_until_tick_ = 0; return; }
    const std::int64_t sp_mps = speed.raw >> Fixed64::FRAC_BITS;
    const std::int64_t ms = cl.control_settle_ms + cl.control_per_mps_ms * sp_mps;
    control_until_tick_ = clock_.tick() + static_cast<std::uint64_t>((ms * kTickRate + 999) / 1000);
}

// G5.80 (§8.181): an outfielder's first touch — on receipt, a won tackle or a steal — takes the ball
// the way he wants to go, to where a real first touch leaves it half a second later (DFL controlled
// first touches); then it rolls (§8.179). A keeper, a held restart or a ball in the air: as before.
void World::firstTouch(SlotIndex slot) {
    if (!(dribble_on_ && first_touch_on_ && !keeper_[slot] && !heldRestart() && ball_.pos.z < Fixed64::fromFraction(1, 2))) return;
    // G5.81 (§8.182): on the tick the ball becomes his, his wish is still the receive's ("meet the
    // pass": at the ball). A real receiver has his next action picked before it arrives; ours picks it
    // on his first tick on the ball (OnBall). So the touch is played then, one tick (33 ms) on, the
    // way his carrier orders want it — the ball sits where he met it for that tick.
    if (touch_defer_) { touch_due_ = slot; touch_due_owned_ = owned_at_tick_; return; }
    playFirstTouch(slot);
}

void World::playFirstTouch(SlotIndex slot) {
    {
        const PlayerState& r = players_[slot];
        bool pressed = false;
        for (SlotIndex j = 0; j < players_.size() && !pressed; ++j)
            if (!sent_off_[j] && players_[j].team != r.team && math::lengthSquared(Vec2{players_[j].pos.x - r.pos.x, players_[j].pos.y - r.pos.y}) < Fixed64::fromInt(9))
                pressed = true;
        const Fixed64 u = (detNoise(match_seed_, clock_.tick(), slot, 54) + Fixed64::one()) * Fixed64::fromFraction(1, 2);
        // Where it should be half a second on, from the real spread (DFL controlled first touches,
        // his gap at 0.5 s: p25 0.59 / med 0.81 / p75 1.13 / p90 1.51 m; pressed 0.62 / 1.08 / 1.80 /
        // 3.66): the touch plays it at his own speed along the line plus that gap over the 0.5 s.
        static const int kG[2][5] = {{300, 590, 810, 1130, 1510}, {300, 620, 1080, 1800, 3660}};   // p0 p25 p50 p75 p90, mm
        const int pi = pressed ? 1 : 0;
        Fixed64 g;
        if (u < Fixed64::fromFraction(1, 4)) g = Fixed64::fromFraction(kG[pi][0], 1000) + Fixed64::fromFraction(kG[pi][1] - kG[pi][0], 1000) * u * Fixed64::fromInt(4);
        else if (u < Fixed64::fromFraction(1, 2)) g = Fixed64::fromFraction(kG[pi][1], 1000) + Fixed64::fromFraction(kG[pi][2] - kG[pi][1], 1000) * (u - Fixed64::fromFraction(1, 4)) * Fixed64::fromInt(4);
        else if (u < Fixed64::fromFraction(3, 4)) g = Fixed64::fromFraction(kG[pi][2], 1000) + Fixed64::fromFraction(kG[pi][3] - kG[pi][2], 1000) * (u - Fixed64::fromFraction(1, 2)) * Fixed64::fromInt(4);
        // The real tail past p75 is mostly not a controlled touch (slow one-touch passes, balls off a
        // man): capped at p75 — a miscontrol of his own is a later model.
        else g = Fixed64::fromFraction(kG[pi][3], 1000);
        Vec2 dir = intents_[slot].move;
        if (math::lengthSquared(dir) < Fixed64::fromFraction(1, 100)) dir = r.face;
        dir = math::normalized(dir);
        Fixed64 along = r.vel.x * dir.x + r.vel.y * dir.y;
        if (along.raw < 0) along = Fixed64::zero();
        // his speed along the line half a second on: easing up, he can't shed more than his footstep
        // braking allows in that time
        Fixed64 wanted = math::length(intents_[slot].move) * r.max_speed * bodies_[slot].dribble();
        if (carry_share_.raw > 0) wanted = wanted * carryShare(slot);
        const Fixed64 shed = steps_.brkCap(along) * Fixed64::fromFraction(1, 2);
        Fixed64 fut = along - shed;
        if (fut < wanted) fut = wanted < along ? wanted : along;
        if (fut.raw < 0) fut = Fixed64::zero();
        // Standing, he lets it die at that gap (the roll loses (1 − decay)·30 m/s per metre: off =
        // that x gap); moving (2 m/s+), he plays it on at his pace plus the gap over the half second.
        const Fixed64 die = (Fixed64::one() - kBallRollDecayPerTick) * Fixed64::fromInt(kTickRate);
        Fixed64 mv = fut / Fixed64::fromInt(2);
        if (mv > Fixed64::one()) mv = Fixed64::one();
        // moving: the dribble touch's push (§8.179) — out to the gap and back under the roll's own
        // deceleration at his pace, so the next touch finds it
        const Fixed64 push = math::fx_sqrt(Fixed64::fromInt(2) * die * (fut + Fixed64::one()) * g);
        Fixed64 off = fut + die * g + (push - die * g) * mv;
        ball_.spin = false;   // G5.156: only an aimed loft carries backspin
        ball_.vel = Vec3{dir.x * off, dir.y * off, Fixed64::zero()};
        if (touch_body_) {
            // G5.81 (§8.182): the gap is from where his BODY will be half a second on, not from
            // where he stands. Running in to meet the pass at 5 m/s, a touch the other way that dies
            // a metre off is 2.5 m behind him before he has stopped (traced: 51 heavy-touch losses a
            // team-match, the ball still behind his run and his wish pointing back at it). His
            // velocity goes toward his wish at the footstep caps (§8.178: braking when shedding,
            // speeding up otherwise), 15 ticks; the ball is played to that spot plus the real gap
            // the way he wants to go — so a man still running the wrong way plays it on along his
            // run (the real touch goes along his line 59%) and turns with it.
            Vec2 v{r.vel.x, r.vel.y}, disp{};
            const Vec2 vt{dir.x * fut, dir.y * fut};
            for (int k = 0; k < kTickRate / 2; ++k) {
                const Vec2 dv{vt.x - v.x, vt.y - v.y};
                const Fixed64 dl = math::length(dv);
                if (dl.raw > 0) {
                    const Fixed64 sp = math::length(v);
                    const Fixed64 a = (v.x * dv.x + v.y * dv.y).raw < 0 ? steps_.brkCap(sp) : steps_.accCap(sp);
                    Fixed64 st = a * kTickDt;
                    if (st > dl) st = dl;
                    v = Vec2{v.x + dv.x / dl * st, v.y + dv.y / dl * st};
                }
                disp = Vec2{disp.x + v.x * kTickDt, disp.y + v.y * kTickDt};
            }
            const Vec2 D{r.pos.x + disp.x + dir.x * g - ball_.pos.x, r.pos.y + disp.y + dir.y * g - ball_.pos.y};
            const Fixed64 dd = math::length(D);
            // there in the half second: a roll covers v0·dt·(1 − r¹⁵)/(1 − r); standing still at the
            // end he lets it die there instead (v0 = (1 − r)·30·d), by his speed then as before
            Fixed64 r15 = Fixed64::one();
            for (int k = 0; k < kTickRate / 2; ++k) r15 = r15 * kBallRollDecayPerTick;
            const Fixed64 timed = dd * die / (Fixed64::one() - r15);
            Fixed64 mv2 = math::length(v) / Fixed64::fromInt(2);
            if (mv2 > Fixed64::one()) mv2 = Fixed64::one();
            const Fixed64 v0 = dd * die + (timed - dd * die) * mv2;
            const Vec2 bdir = dd.raw > 0 ? Vec2{D.x / dd, D.y / dd} : dir;
            ball_.spin = false;   // G5.156: only an aimed loft carries backspin
            ball_.vel = Vec3{bdir.x * v0, bdir.y * v0, Fixed64::zero()};
        }
        last_touch_tick_ = clock_.tick();   // the first touch IS his touch
        ++first_touches_;
    }
}

// G5.131 (§8.232): the carrier's share of his dribble pace — his drawn pace for the spell, else carry_share.
math::Fixed64 World::carryShare(SlotIndex slot) const {
    if (!carry_pace_on_ || carry_pace_.raw <= 0) return carry_share_;
    if (carry_pace_free_m_.raw > 0) {   // §8.239: faced inside carry_pace_free_m he goes at his full share — the take-on burst
        const Fixed64 r2 = carry_pace_free_m_ * carry_pace_free_m_;
        for (SlotIndex j = 0; j < players_.size(); ++j)
            if (!sent_off_[j] && players_[j].team != players_[slot].team && math::lengthSquared(Vec2{players_[j].pos.x - players_[slot].pos.x, players_[j].pos.y - players_[slot].pos.y}) < r2) return carry_share_;
    }
    const Fixed64 top = players_[slot].max_speed * bodies_[slot].dribble();
    if (top.raw <= 0) return carry_share_;
    // a target speed, not a cap on his wish: a carrier makes ~2/3 of his wish (turns, touches, going
    // back to the ball — full wish settled 4.5 m/s), so he pushes while under his pace and eases over it
    // (gain carry_pace_gain, 4 [FH]; 10 settled no faster — the cap is elsewhere, §8.232).
    const auto& p = players_[slot];
    const Fixed64 v = math::length(Vec2{p.vel.x, p.vel.y});
    // G5.225 (§8.331): the pace is drawn from every real spell, but a real man on the ball near his own goal hardly moves
    // (DFL BAND TIME, his own speed med: 2.1 m/s within 35 m of his line, 2.8 the next 17.5 m, 3.2-3.8 beyond; ours 3.3 /
    // 3.0) — it is played across the back, not run out of it. His pace x a row by where he is.
    Fixed64 pace = carry_pace_;
    {   const Fixed64 own_d = half_x_ + p.pos.x * attackDir(p.team);
        if (own_d < Fixed64::fromInt(35)) { if (carry_pace_own3_.raw > 0) pace = pace * carry_pace_own3_; }
        else if (own_d < Fixed64::fromFraction(525, 10)) { if (carry_pace_own_mid_.raw > 0) pace = pace * carry_pace_own_mid_; } }
    Fixed64 s = (pace + carry_pace_gain_ * (pace - v)) / top;
    if (s.raw < 0) s = Fixed64::zero();
    return s < carry_share_ ? s : carry_share_;
}

void World::giveBall(SlotIndex slot) {
    if (slot >= players_.size()) return;
    const PlayerState& p = players_[slot];
    ball_ = BallState{};
    ball_.owner = slot;
    owned_at_tick_ = clock_.tick();
    control_until_tick_ = 0;   // a placed ball: nothing to control
    hold_until_tick_ = 0;
    ball_.pos = Vec3{p.pos.x + p.face.x * kBallCarryLead, p.pos.y + p.face.y * kBallCarryLead, Fixed64::zero()};
    last_touch_team_ = p.team;
    restart_team_ = 0xFF;
    penalty_open_ = false;
    out_stage_ = 0;
    box_clear_team_ = 0xFF;
    offside_mask_ = 0;
    called_mask_ = 0;
    offside_team_ = 0xFF;
}

void World::awardKickoff(std::uint8_t team, std::vector<MatchEvent>& events) {
    ball_ = BallState{};  // centre spot, at rest, free of carriers
    restart_team_ = team;
    restart_kind_ = MatchEventType::Kickoff;
    restart_spot_ = Vec3{};   // Law 8.1: the centre mark (it kept the last restart's spot)
    restart_ready_tick_ = 0;
    penalty_open_ = false;   // Law 7.4: in the goal or out of play = completed
    drop_for_ = 0xFF;
    out_stage_ = 0;
    deflected_from_ = 0xFF;
    last_touch_team_ = team;   // kicking off isn't winning the ball
    box_clear_team_ = 0xFF;
    offside_mask_ = 0;
    called_mask_ = 0;
    offside_team_ = 0xFF;
    events.push_back({MatchEventType::Kickoff, team});
}

void World::awardRestart(MatchEventType type, std::uint8_t team,
                         const Vec3& spot, std::vector<MatchEvent>& events) {
    ball_ = BallState{};
    ball_.pos = spot;
    out_stage_ = 0;
    setRestart(type, team, spot, events);
    restart_ready_tick_ = 0;
}

void World::setRestart(MatchEventType type, std::uint8_t team, const Vec3& spot,
                       std::vector<MatchEvent>& events) {
    restart_team_ = team;
    restart_kind_ = type;
    restart_spot_ = spot;
    penalty_open_ = false;   // Law 7.4: in the goal or out of play = completed
    drop_for_ = 0xFF;
    deflected_from_ = 0xFF;
    // The dead ball is theirs: taking it isn't a turnover (no counter-press
    // on a goal kick — the old last toucher made it look like a lost ball).
    last_touch_team_ = team;
    box_clear_team_ = type == MatchEventType::GoalKick ? static_cast<std::uint8_t>(team ^ 1) : 0xFF;
    offside_mask_ = 0;
    called_mask_ = 0;
    offside_team_ = 0xFF;
    events.push_back({type, team});
}

// Law 8.1 (mig 5380): the referee signals the kick-off when every player is in his own half (on the halfway line
// counts: Law 1, lines belong to the areas they bound) and the side not kicking off is at least the kick-off
// distance from the ball. The taker stands at the ball and is not asked.
bool World::kickoffSet(SlotIndex taker) const {
    FH_BEHAVIOUR(law_kickoff_signal);
    const Fixed64 rr = kickoff_m_ * kickoff_m_;
    for (SlotIndex j = 0; j < players_.size(); ++j) {
        if (sent_off_[j]) continue;
        if (j == taker) continue;
        const PlayerState& p = players_[j];
        if ((p.pos.x * attackDir(p.team)).raw > 0) return false;   // in the half he attacks
        if (p.team != restart_team_ &&
            math::lengthSquared(Vec2{p.pos.x - ball_.pos.x, p.pos.y - ball_.pos.y}) < rr) return false;
    }
    return true;
}

// Law 8.1 (mig 5381): for the second half the teams change ends and attack the opposite goals. The players come
// back out at the other end where they stood, turned half a turn about the centre mark (a team's left-back is still
// on its left): positions, facing and planted feet; standing, as after the interval. The officials keep their
// touchlines and halves (they don't change ends); the ball is the kick-off's.
void World::changeEnds() {
    FH_BEHAVIOUR(law_change_ends);
    if (!change_ends_) return;
    attack_[0] = -attack_[0];
    attack_[1] = -attack_[1];
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        const PlayerState& p = players_[i];
        placePlayer(i, Vec3{-p.pos.x, -p.pos.y, Fixed64::zero()}, Vec2{-p.face.x, -p.face.y});
        if (i < feet_.size())
            for (auto& f : feet_[i].plant) f = Vec2{-f.x, -f.y};
    }
}

void World::tickClock(std::vector<MatchEvent>& events) {
    // Law 7.4 / 14: a penalty is completed when the ball stops moving (or another touch, a goal or out of play,
    // which clear it where they happen).
    if (penalty_open_ && !ball_.owner && ball_.kick_alive == 0 && ball_.pos.z.raw <= 0 &&
        ball_.vel.x.raw == 0 && ball_.vel.y.raw == 0) penalty_open_ = false;
    if (half_length_ticks_ == 0) return;  // untimed sandbox
    ++match_clock_;
    // G5.146 (§8.250, Law 7): each half runs its length plus the time lost to stoppages, the referee's
    // allowance shown in whole minutes, decided as the half's own time runs out.
    const std::uint32_t base_end = period_ == 1 ? half_length_ticks_ : half_length_ticks_ * 2;
    if (match_clock_ == base_end && added_share_.raw > 0) {
        const Fixed64 lost_min = Fixed64::fromInt(static_cast<std::int64_t>(lost_ticks_)) * added_share_ / Fixed64::fromInt(60 * kTickRate);
        std::int64_t mins = lost_min.raw >> Fixed64::FRAC_BITS;
        if ((lost_min - Fixed64::fromInt(mins)).raw > 0) ++mins;   // rounded up
        half_end_ = base_end + static_cast<std::uint32_t>(mins * 60 * kTickRate);
    }
    const std::uint32_t end = half_end_ > base_end ? half_end_ : base_end;
    if (match_clock_ >= end && penaltyPending()) return;   // Law 7.4: the half is extended until the penalty is completed
    if (period_ == 1 && match_clock_ >= end) {
        period_ = 2;
        match_clock_ = half_length_ticks_;   // the second half starts at 45:00 whatever was added
        lost_ticks_ = 0; half_end_ = 0;
        events.push_back({MatchEventType::HalfTime, 0});
        changeEnds();   // Law 8.1
        // Second half kicks off to the team that didn't open the match.
        awardKickoff(kickoff_team_ == 0 ? 1 : 0, events);
    } else if (period_ == 2 && match_clock_ >= end) {
        endMatch(events);
    }
}

// Full time — or a match abandoned (Law 3: a side below its minimum). Perpetual sandbox: full reset, the opening
// kickoff alternates, and everyone sent off comes back for the next match with a clean record (Law 12.4).
void World::endMatch(std::vector<MatchEvent>& events) {
    {
        lost_ticks_ = 0; half_end_ = 0;
        events.push_back({MatchEventType::FullTime, 0});
        clearDiscipline();
        // Perpetual sandbox: full reset, opening kickoff alternates.
        score_[0] = score_[1] = 0;
        match_clock_ = 0;
        period_ = 1;
        if (attack_[0] < 0) changeEnds();   // the next match: home attacks +x again
        kickoff_team_ = kickoff_team_ == 0 ? 1 : 0;
        awardKickoff(kickoff_team_, events);
    }
    match_ended_ = true;
}

// ---- Law 12.4 (mig 5384): cautions and sending-offs ------------------------------------------------------------

int World::onField(std::uint8_t team) const {
    int n = 0;
    for (SlotIndex i = 0; i < players_.size(); ++i) if (players_[i].team == team && !sent_off_[i]) ++n;
    return n;
}

bool World::caution(SlotIndex s, std::vector<MatchEvent>& events) {
    FH_BEHAVIOUR(law_caution);
    if (sent_off_[s]) return false;
    const std::uint8_t t = players_[s].team & 1;
    ++yellows_[t]; ++discipline_ver_;
    events.push_back({MatchEventType::Caution, players_[s].team});
    if (++cautions_[s] < 2) return false;
    FH_BEHAVIOUR(law_second_caution);   // a second caution in the same match: sent off
    ++second_yellows_[t];
    dismiss(s, events);
    return true;
}

void World::sendOff(SlotIndex s, std::vector<MatchEvent>& events) {
    if (sent_off_[s]) return;
    ++reds_[players_[s].team & 1]; ++discipline_ver_;
    dismiss(s, events);
}

void World::dismiss(SlotIndex s, std::vector<MatchEvent>& events) {
    FH_BEHAVIOUR(law_sent_off_leaves);
    if (sent_off_[s]) return;
    sent_off_[s] = true; ++discipline_ver_;
    PlayerState& p = players_[s];
    events.push_back({MatchEventType::SendingOff, p.team});
    if (ball_.owner && *ball_.owner == s) ball_.owner.reset();
    // He leaves the field: off beyond the touchline level with halfway, out of every count and reach.
    p.pos = Vec3{Fixed64::zero(), -(half_y_ + Fixed64::fromInt(12)), Fixed64::zero()};
    p.vel = Vec3{}; p.recovery_ticks = 0; p.recovery_kind = 0; p.dive_ticks = 0;
    intents_[s] = MoveIntent{}; actions_[s] = Action::None;
    if (keeper_[s]) {
        // Law 3: one of the players must be the goalkeeper. No substitutes: the outfielder nearest his goal takes the gloves.
        FH_BEHAVIOUR(law_keeper_sent_off);
        keeper_[s] = false;
        const Fixed64 gx = ownGoalX(p.team);
        SlotIndex best = 0xFF; Fixed64 bd{};
        for (SlotIndex j = 0; j < players_.size(); ++j) {
            if (sent_off_[j] || players_[j].team != p.team) continue;
            const Fixed64 d = math::fx_abs(players_[j].pos.x - gx);
            if (best == 0xFF || d < bd) { best = j; bd = d; }
        }
        if (best != 0xFF) keeper_[best] = true;
    }
    if (onField(p.team) < players_min_) {
        FH_BEHAVIOUR(law_abandoned_below_seven);   // Law 3.1: a match may not continue with fewer than seven a side
        ++abandoned_;
        events.push_back({MatchEventType::Abandoned, p.team});
        endMatch(events);
    }
}

void World::clearDiscipline() {
    for (SlotIndex i = 0; i < players_.size(); ++i) {
        if (sent_off_[i] || cautions_[i]) ++discipline_ver_;
        sent_off_[i] = false; cautions_[i] = 0;
    }
    keeper_ = keeper_at_start_.empty() ? keeper_ : keeper_at_start_;
}

std::vector<MatchEvent> World::tick() {
    std::vector<MatchEvent> events;
    action_log_.clear();   // R2
    match_ended_ = false;
    for (SlotIndex i = 0; i < players_.size(); ++i) if (sent_off_[i]) actions_[i] = Action::None;   // Law 12.4: he has left
    tickDives();
    tickPlayers();
    officials_.tick(*this);   // G4.88: the crew moves after the players
    tickTackles(events);
    tickPossessionAndKicks(events);
    tickFreeBall(events);
    tickStoppage(events);
    tickClock(events);
    // Actions are per-tick: consumed by the owner's kick above, discarded
    // for everyone else, so a stale tap can't fire ticks later.
    for (auto& a : actions_) a = Action::None;
    for (auto& c : carry_m_) c = 0;
    for (auto& a : has_aim_) a = 0;
    for (auto& p : pass_to_) p = 0xFF;
    clock_.advance();
    return events;
}

// G5.37 (§8.135): the vertical launch speed for a strike of horizontal speed v
// to pass height h at d metres along the ground, on the airborne law
// (BallFlight::step + gravity), by bisection — the lowest lift that gets there.
Fixed64 World::shotLift(Fixed64 v, Fixed64 d, Fixed64 h) const {
    auto heightAt = [&](Fixed64 vz) {
        Vec3 vel{v, Fixed64::zero(), vz};
        Vec3 pos{Fixed64::zero(), Fixed64::zero(), ball_flight_.ball().radius()};
        for (int t = 0; t < 300 && pos.x < d; ++t) {
            ball_flight_.step(vel);
            vel.z -= kGravity * kTickDt;
            pos += vel * kTickDt;
            if (pos.z.raw < 0) return pos.z;
        }
        return pos.z;
    };
    Fixed64 lo = Fixed64::zero(), hi = Fixed64::fromInt(16);
    for (int i = 0; i < 18; ++i) {
        const Fixed64 mid = (lo + hi) * Fixed64::fromFraction(1, 2);
        if (heightAt(mid) < h) lo = mid; else hi = mid;
    }
    return hi;
}

}  // namespace fh::game::core
