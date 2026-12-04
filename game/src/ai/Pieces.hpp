// game/src/ai/Pieces.hpp
//
// SLICE 3 — PIECES DECIDE (docs/game-brains.md §10b, §10c; owner 12/04 "yes, start slice 3 with marking").
//
// A PIECE is one football idea written once as a class: it RECOGNISES its situation from what its player perceives
// (his own read of whose ball it is, what he has been given to do) and names the state that EXECUTES it. Every player
// holds an ordered array of pointers to the pieces he has (his PieceBook); each tick, out of possession, his brain walks
// HIS array: the first piece that applies wins, none applies → his instinct (holding his block spot).
//
//   the library        Press · DoubleTeam · Marking · …          (written once; fix one, every holder improves)
//   a player's array   [Press, DoubleTeam, Marking]  + instinct   (today's engine — everyone, so nothing changes)
//
// Always playable (§10b): today's engine is everyone's starting array, in today's order, so the goldens do not move.
// Arrays only differ when a model, a coach or a player is given his own (a man without Marking holds his spot instead).
//
// The seam (§10c): a piece reads only what its own player perceives and was told, never another brain's state, and ends
// in a state that gives HIS orders (an Intent). Today Marking still reads the block's assignment of who marks whom — a
// team-level job list; "his copy of his job" (game/CONCEPTS.md slice 3) replaces that with his own.
//
// Marking is the first piece wrapped as its own class (12/04). Press and DoubleTeam are the old branches of Pick behind
// the same interface, next to be wrapped the same way.

#pragma once

#include "ai/Players.hpp"
#include "taxonomy/Taxonomy.gen.hpp"

#include <array>
#include <cstdint>

namespace fh::game::ai {

class Piece {
public:
    virtual ~Piece() = default;
    virtual const char* name() const = 0;
    virtual tax::Beh code() const = 0;   // its behaviour row (game_engine_behaviours) — no row, no piece
    // His situation, as he perceives it, is this piece's (Pick has already settled he is defending, outfield, not on
    // the ball, not the loose ball's man).
    virtual bool applies(const PlayerAgent& a, const PlayerCtx& c) const = 0;
    // The state that executes it.
    virtual const PlayerState* state() const = 0;
};

// How well HE holds it — 1 = as the engine always played it (mastery is read by nothing yet; it is where per-player
// quality lands).
struct Holding {
    const Piece* piece = nullptr;
    math::Fixed64 mastery = math::Fixed64::one();
};

// One man's pieces out of possession, in priority order.
class PieceBook {
public:
    static constexpr int kMax = 8;
    PieceBook() = default;
    // Today's engine: Press, DoubleTeam, Marking (in that order).
    static PieceBook engineDefault();
    int size() const { return n_; }
    const Holding& at(int i) const { return h_[static_cast<std::size_t>(i)]; }
    bool holds(const Piece* p) const;
    void add(const Piece* p, math::Fixed64 mastery = math::Fixed64::one());
    bool drop(const Piece* p);   // coaching one out = take the pointer away
    // His brain loop: the first piece that applies, nullptr = none (his instinct takes over).
    const Piece* pick(const PlayerAgent& a, const PlayerCtx& c) const;

private:
    std::array<Holding, kMax> h_{};
    int n_ = 0;
};

// The library (one instance each).
namespace pieces {
const Piece* press();
const Piece* doubleTeam();
const Piece* marking();
}  // namespace pieces

}  // namespace fh::game::ai
