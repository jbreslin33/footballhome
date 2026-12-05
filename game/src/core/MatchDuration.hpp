// game/src/core/MatchDuration.hpp
//
// Law 7 — The Duration of the Match (IFAB Laws of the Game). The one place the
// engine holds how long a half is: two equal halves of 45 minutes (7.1).
//
// The number is a DB row (game_law_measures, mig 5378; "law.7.half_minutes" in
// ModelParams), the Law's own 45 as the fallback for tests and DB-down boots.
// The daemon (main.cpp) and the concept clips build the World's half length from
// it; GAME_HALF_MINUTES, when set, is the shorter halves the Law allows only when
// agreed before the start (7.1), a dev choice, never the default.
//
// The rest of Law 7 lives in the World (core/World.cpp tickClock): the allowance
// for time lost (7.3: the referee's stoppages, decided as the half's own time runs
// out, rounded up to whole minutes) and the half extended for a penalty kick until
// it is completed (7.4). The half-time interval (7.2, "law.7.interval_min", mig
// 5379) is the server's: taken only when a human holds a slot at the whistle
// (server/GameServer startInterval), brains alone play straight on. Drinks and
// cooling breaks, extra time and abandoned matches (7.5) are listed, not in the engine.

#pragma once

#include "core/Clock.hpp"
#include "core/ModelParams.hpp"

#include <cstdint>

namespace fh::game::core {

class MatchDuration {
public:
    MatchDuration() : MatchDuration(ModelParams{}) {}
    explicit MatchDuration(const ModelParams& p)
        : half_min_{p.integer("law.7.half_minutes", 45)}, interval_min_{p.integer("law.7.interval_min", 15)} {}

    int halfMinutes() const noexcept { return half_min_; }
    std::uint32_t halfLengthTicks() const noexcept { return ticksFor(half_min_); }
    int intervalMinutes() const noexcept { return interval_min_; }
    std::uint32_t intervalTicks() const noexcept { return ticksFor(interval_min_); }
    static std::uint32_t ticksFor(int minutes) noexcept {
        return minutes > 0 ? static_cast<std::uint32_t>(minutes) * 60u * static_cast<std::uint32_t>(kTickRate) : 0u;
    }

private:
    int half_min_, interval_min_;
};

}  // namespace fh::game::core
