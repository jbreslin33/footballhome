// game/src/core/MatchBall.hpp
//
// Law 2 — The Ball (IFAB Laws of the Game). The one place the engine holds the
// match ball's size and mass: the flight's drag (BallFlight, Goff & Carré) reads
// its diameter and mass, the World reads its radius (Law 9: out only when the
// WHOLE ball is over the line; the goal: wholly over the line between the posts).
//
// The numbers are DB rows (game_law_measures, mig 5374; loaded as "law.2.<code>"
// into ModelParams, milli-units). The Law sets ranges — circumference 68-70 cm,
// mass 410-450 g at the start of the match, pressure 0.6-1.1 atm — and ours is
// the ball Goff & Carré measured (2009): 0.218 m across (68.5 cm round), 0.424 kg.
// The fallbacks here are those numbers, for tests and DB-down boots. Pressure is
// not modelled (the bounce's restitution and skid are grass + ball together).

#pragma once

#include "core/ModelParams.hpp"
#include "math/Fixed64.hpp"
#include "math/FixedMath.hpp"

namespace fh::game::core {

class MatchBall {
public:
    MatchBall() : MatchBall(ModelParams{}) {}

    explicit MatchBall(const ModelParams& p)
        : diameter_{p.fixed("law.2.diameter_m", 218)},
          radius_{math::Fixed64::fromFraction(static_cast<std::int32_t>(p.milli("law.2.diameter_m", 218)), 2000)},
          mass_{p.fixed("law.2.mass_kg", 424)} {}

    math::Fixed64 diameter() const noexcept { return diameter_; }
    math::Fixed64 radius() const noexcept { return radius_; }
    math::Fixed64 mass() const noexcept { return mass_; }
    // The cross-section the air pushes on (m²).
    math::Fixed64 area() const noexcept { return math::FX_PI * diameter_ * diameter_ / 4; }

private:
    math::Fixed64 diameter_, radius_, mass_;
};

}  // namespace fh::game::core
