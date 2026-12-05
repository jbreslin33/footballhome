// game/src/core/Pitch.hpp
//
// Law 1 — The Field of Play (IFAB Laws of the Game 2025/26). The one place the
// engine holds the pitch: its size and every marking the Laws draw on it. Every
// class that asks "is he in the box", "where is the penalty mark", "is the ball
// between the posts" asks this, never its own copy of 16.5 / 20.16 / 11 / 7.32.
//
// The numbers are DB rows (game_law_measures, mig 5370; loaded as
// "law.1.<code>" into ModelParams, metres in milli-units). The fallbacks here
// are the Law's own numbers, used only when the DB has no row (tests, DB-down
// boots), so the sandbox always boots on a legal pitch.
//
// The Law measures each area from the goal: the goal area runs 5.5 m out from
// the inside of each post and 5.5 m into the field; the penalty area 16.5 m.
// So their half-widths are the goal's half-width plus that depth (9.16, 20.16).
// The size is a choice inside the Law (length 90-120 m, width 45-90 m;
// international matches 100-110 x 64-75): ours is 105 x 68.

#pragma once

#include "core/ModelParams.hpp"
#include "math/Fixed64.hpp"

namespace fh::game::core {

class Pitch {
public:
    // The Law's numbers on a 105 x 68 pitch.
    Pitch() : Pitch(ModelParams{}) {}

    // From the DB rows ("law.1.<code>"), the Law's numbers where a row is missing.
    explicit Pitch(const ModelParams& p)
        : half_x_{half(p.milli("law.1.field_length_m", 105000))},
          half_y_{half(p.milli("law.1.field_width_m", 68000))},
          goal_half_w_{half(p.milli("law.1.goal_width_m", 7320))},
          goal_h_{p.fixed("law.1.goal_height_m", 2440)},
          goal_area_m_{p.fixed("law.1.goal_area_m", 5500)},
          penalty_area_m_{p.fixed("law.1.penalty_area_m", 16500)},
          penalty_mark_m_{p.fixed("law.1.penalty_mark_m", 11000)},
          penalty_arc_m_{p.fixed("law.1.penalty_arc_radius_m", 9150)},
          centre_circle_m_{p.fixed("law.1.centre_circle_radius_m", 9150)},
          corner_arc_m_{p.fixed("law.1.corner_arc_radius_m", 1000)},
          post_w_{p.fixed("law.1.post_width_max_m", 120)} {}

    // The same markings on a pitch of another size (unit tests, small-sided).
    Pitch resized(math::Fixed64 half_x, math::Fixed64 half_y) const {
        Pitch out = *this;
        out.half_x_ = half_x;
        out.half_y_ = half_y;
        return out;
    }

    // Size: half the length (goal line at ±halfX) and half the width (touchline at ±halfY).
    math::Fixed64 halfX() const noexcept { return half_x_; }
    math::Fixed64 halfY() const noexcept { return half_y_; }

    // The goal: posts at ±goalHalfWidth on the goal line, crossbar at goalHeight.
    math::Fixed64 goalHalfWidth() const noexcept { return goal_half_w_; }
    math::Fixed64 goalHeight() const noexcept { return goal_h_; }
    // The goalposts and crossbar (Law 1, mig 5382): round, postWidth across, standing on the goal line (as wide as
    // they are) — the posts' inner faces at ±goalHalfWidth, the bar's lower edge at goalHeight. The World bounces the
    // ball off them (Law 10: a goal only when the whole ball passes between them and under it).
    math::Fixed64 postWidth() const noexcept { return post_w_; }

    // The goal area: goalAreaDepth off the goal line, ±goalAreaHalfWidth across.
    math::Fixed64 goalAreaDepth() const noexcept { return goal_area_m_; }
    math::Fixed64 goalAreaHalfWidth() const noexcept { return goal_half_w_ + goal_area_m_; }

    // The penalty area: penaltyAreaDepth off the goal line, ±penaltyAreaHalfWidth across.
    math::Fixed64 penaltyAreaDepth() const noexcept { return penalty_area_m_; }
    math::Fixed64 penaltyAreaHalfWidth() const noexcept { return goal_half_w_ + penalty_area_m_; }

    // The penalty mark (off the goal line, on the centre), the arc round it outside the area,
    // the centre circle and the corner arc.
    math::Fixed64 penaltyMarkDistance() const noexcept { return penalty_mark_m_; }
    math::Fixed64 penaltyArcRadius() const noexcept { return penalty_arc_m_; }
    math::Fixed64 centreCircleRadius() const noexcept { return centre_circle_m_; }
    math::Fixed64 cornerArcRadius() const noexcept { return corner_arc_m_; }

    // Is a point inside the penalty area at the end whose goal line is at x = end_sign * halfX?
    bool inPenaltyArea(math::Fixed64 x, math::Fixed64 y, int end_sign) const noexcept {
        const math::Fixed64 off = end_sign > 0 ? half_x_ - x : x + half_x_;
        return off >= math::Fixed64::zero() && off <= penalty_area_m_ && math::fx_abs(y) <= penaltyAreaHalfWidth();
    }

private:
    static math::Fixed64 half(std::int64_t milli) {
        return math::Fixed64::fromFraction(static_cast<std::int32_t>(milli), 2000);
    }

    math::Fixed64 half_x_, half_y_, goal_half_w_, goal_h_, goal_area_m_, penalty_area_m_,
        penalty_mark_m_, penalty_arc_m_, centre_circle_m_, corner_arc_m_, post_w_;
};

}  // namespace fh::game::core
