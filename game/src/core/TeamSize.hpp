// game/src/core/TeamSize.hpp
//
// Law 3.1 — The Players, number of players (IFAB Laws of the Game): a match is
// played by two teams of at most eleven, one of whom must be the goalkeeper, and
// may not start or continue if either team has fewer than seven.
//
// The numbers are DB rows (game_law_measures, mig 5375; "law.3.<code>" in
// ModelParams), the Law's own as fallbacks. The match loader asks it before a
// match (server::loadMatchFromDb): a side outside 7-11 or without exactly one
// keeper is not a match the Laws allow, and the daemon refuses to start it.
// Drills and sandboxes (the teaching rooms, 2v2 tests) are not matches and do not ask.
// Substitutes, the captain and sent-off players are Law 3 too and not in the
// engine yet (no one leaves the field; no cards).

#pragma once

#include "core/ModelParams.hpp"

#include <string>

namespace fh::game::core {

class TeamSize {
public:
    TeamSize() : TeamSize(ModelParams{}) {}
    explicit TeamSize(const ModelParams& p)
        : max_{p.integer("law.3.players_max", 11)}, min_{p.integer("law.3.players_min", 7)} {}

    int maxOnField() const noexcept { return max_; }
    int minOnField() const noexcept { return min_; }

    // Empty if a side of `on_field` players with `keepers` goalkeepers may play a match; else why not.
    std::string check(int on_field, int keepers) const {
        if (on_field > max_) return "Law 3: at most " + std::to_string(max_) + " players a side, not " + std::to_string(on_field);
        if (on_field < min_) return "Law 3: a match may not start with fewer than " + std::to_string(min_) + " a side (" + std::to_string(on_field) + ")";
        if (keepers != 1) return "Law 3: one player must be the goalkeeper (" + std::to_string(keepers) + " named)";
        return {};
    }

private:
    int max_, min_;
};

}  // namespace fh::game::core
