// game/src/ai/concepts/TechniqueOf.hpp
//
// R2 of "a rating for every action" (owner 11/30: "every action a player can do needs a rating" · "remember we are
// building a taxonomy and then putting that into c++ engine"). Names what a man just EXECUTED (core::ActionRecord,
// World::actionLog) as the taxonomy technique it is — game_techniques.code, the 🦶 Techniques tab — so the harness can
// count our techniques against the real ones (game_technique_real) and, from R3, each technique's rating can scale it.
//
// The rules are the ones game/scripts/benchmarks_statsbomb_techniques.py uses on the real events, so the counts compare:
//   restarts by the held restart; shots placed (≤ 22 m from goal) / long range; passes by kind and weight — a short
//   ground pass < 15 m, driven 15–30 m, driven long 30 m+, a loft 30 m+ long, a chip < 25 m, weighted to die = a
//   through ball; crosses far post when aimed > 3.7 m off the middle, else driven high; headers by what they did; foot
//   clearances; the keeper's punt as a drop kick; tackles on the Tackles-and-duels group (the source does not split them).
// Second tags: first time (a pass → pass-one-touch, a shot → shot-first-time), 35 m+ across (pass-switch), a headed
// duel (def-aerial-duel). Every code must be a game_techniques row (game/scripts/check_techniques.sh).
#pragma once

#include "ai/Orders.hpp"
#include "core/World.hpp"

namespace fh::game::ai::concepts {

struct TechniqueTags {
    const char* primary = nullptr;   // the technique (game_techniques.code); nullptr = not one we name yet
    const char* second = nullptr;    // a second tag on the same action, or nullptr
};

// r: what he did; why: his orders' why that tick; team: his team (0 attacks +x); half_x: half the pitch length (m).
TechniqueTags techniqueOf(const core::ActionRecord& r, Why why, math::Fixed64 attack_dir, math::Fixed64 half_x);   // attack_dir: World::attackDir of his side

// Every code techniqueOf can return — the checker compares them with the taxonomy.
extern const char* const kTechniqueCodes[];
extern const int kTechniqueCodeCount;

}  // namespace fh::game::ai::concepts
