// game/src/server/Kits.hpp — which kit each side wears: the two are always told apart.
//
// Owner 11/25: "the colors of the teams in sim always need to be distinct no red and diff red etc".
// As in a real match: the home side wears its home kit and the AWAY side changes. It wears the
// first of its kits (home, then its change kits in order, game_demo_team_change_kits mig 1923)
// whose SHIRT is clearly apart from the home shirt. Only when none of the away side's kits is
// apart does the home side change too, the first pair that works. When no pair works the most
// apart pair is worn.
//
// "Clearly apart" = the shirts are in different colour FAMILIES (owner: "no red and diff red"):
// red (claret, maroon, pink with it), orange, yellow, green, sky, blue (royal, navy), purple, white,
// grey, black — read from the shirt's hue, saturation and lightness (HSL, in integers). Two very dark shirts
// (navy against black) always clash: from above they are the same. [FH] the band edges are picked
// by eye for a top-down pitch, not fitted. Shirts only: from above, a man is his shirt. A colour
// of -1 (the client's default) is never called a clash. When no pair is apart, the pair furthest
// apart by the redmean distance [Riemersma, "Colour metric", compuphase.com] is worn.
//
// Law 4.3 (mig 5377) — the rest of the colours: "each goalkeeper must wear colours that are
// distinguishable from the other players and the match officials", and the teams from the officials.
// After the two sides, each keeper wears the first of his club's real goalkeeper kits whose shirt is
// apart from both sides' shirts (the away keeper also apart from the home keeper when one of his is;
// the Law lets two keepers match when neither has another shirt). Then the officials wear the first of
// their shirts (game_official_kits) apart from all four. Nothing apart: the most apart, as above.
//
// Cosmetic, never the sim: integers only (the server lints out floating point), nothing the World reads.

#pragma once

#include "persistence/FormationStore.hpp"

#include <vector>

namespace fh::game::server {

enum class Family { Red, Orange, Yellow, Green, Sky, Blue, Purple, White, Grey, Black };
Family familyOf(std::int32_t rgb);
// Redmean distance SQUARED between two 0xRRGGBB colours (0 = the same): the fallback's tie-break.
long colourGap2(std::int32_t a, std::int32_t b);
// The two shirts can be told apart (either unknown = yes).
bool shirtsApart(const persistence::Kit& a, const persistence::Kit& b);

struct WornKits {
    persistence::Kit home, away;
    int home_index = 0, away_index = 0;   // into each side's kits (0 = its home kit)
    // Law 4.3: the keepers (index into each club's keeper kits, -1 = none listed) and the officials.
    persistence::Kit home_keeper, away_keeper, officials;
    int home_keeper_index = -1, away_keeper_index = -1, officials_index = -1;
};
WornKits chooseKits(const std::vector<persistence::Kit>& home, const std::vector<persistence::Kit>& away);
// The whole of Law 4.3: the sides as chooseKits above, then each keeper, then the officials.
WornKits chooseKits(const std::vector<persistence::Kit>& home, const std::vector<persistence::Kit>& away,
                    const std::vector<persistence::Kit>& home_keeper, const std::vector<persistence::Kit>& away_keeper,
                    const std::vector<persistence::Kit>& officials);

}  // namespace fh::game::server
