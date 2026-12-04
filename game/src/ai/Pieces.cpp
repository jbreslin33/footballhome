// game/src/ai/Pieces.cpp — the piece library (slice 3, docs/game-brains.md §10b; see Pieces.hpp).
#include "ai/Pieces.hpp"

#include "ai/DefendingBlock.hpp"
#include "taxonomy/Behaviour.hpp"

namespace fh::game::ai {

namespace {

// The one man his side has sent to their carrier (DefendingBlock::presser) — still the old Pick branch.
class PressPiece final : public Piece {
public:
    const char* name() const override { return "press the ball"; }
    tax::Beh code() const override { return tax::Beh::press_ball; }
    bool applies(const PlayerAgent& a, const PlayerCtx& c) const override { return c.block.presser(c.team.team) == a.slot; }
    const PlayerState* state() const override { return DefendingBlock::pressBall(); }
};

// The second man onto the carrier (ai/concepts/DoubleTeam) — still the old Pick branch.
class DoubleTeamPiece final : public Piece {
public:
    const char* name() const override { return "double-team the ball"; }
    tax::Beh code() const override { return tax::Beh::piece_double_team; }
    bool applies(const PlayerAgent& a, const PlayerCtx& c) const override {
        FH_BEHAVIOUR(piece_double_team);
        return c.block.doubleTeams(c.team.team, a.slot);
    }
    const PlayerState* state() const override { return DefendingBlock::doubleTeamBall(); }
};

// MARKING (12/04, the first piece wrapped as its own class). Recognises: he reads that they have the ball (Pick) and he
// has a man to mark — the block's assignment (G5.72: their man in his zone, within the marking radius for his band;
// the handover between zones is the block's). Executes: MarkMan — goal-side of his man at the stand-off for the band, or
// the marking mind (ai/concepts/Marking) when physics.mark.mind is on. A man who does not hold it holds his block spot.
class MarkingPiece final : public Piece {
public:
    const char* name() const override { return "mark his man"; }
    tax::Beh code() const override { return tax::Beh::piece_marking; }
    bool applies(const PlayerAgent& a, const PlayerCtx& c) const override {
        FH_BEHAVIOUR(piece_marking);
        return c.block.markOf(c.team.team, a.slot) >= 0;
    }
    const PlayerState* state() const override { return DefendingBlock::markMan(); }
};

const PressPiece kPress;
const DoubleTeamPiece kDoubleTeam;
const MarkingPiece kMarking;

}  // namespace

namespace pieces {
const Piece* press() { return &kPress; }
const Piece* doubleTeam() { return &kDoubleTeam; }
const Piece* marking() { return &kMarking; }
}  // namespace pieces

PieceBook PieceBook::engineDefault() {
    PieceBook b;
    b.add(pieces::press());
    b.add(pieces::doubleTeam());
    b.add(pieces::marking());
    return b;
}

bool PieceBook::holds(const Piece* p) const {
    for (int i = 0; i < n_; ++i)
        if (h_[static_cast<std::size_t>(i)].piece == p) return true;
    return false;
}

void PieceBook::add(const Piece* p, math::Fixed64 mastery) {
    if (!p || n_ >= kMax || holds(p)) return;
    h_[static_cast<std::size_t>(n_++)] = Holding{p, mastery};
}

bool PieceBook::drop(const Piece* p) {
    for (int i = 0; i < n_; ++i) {
        if (h_[static_cast<std::size_t>(i)].piece != p) continue;
        for (int j = i; j + 1 < n_; ++j) h_[static_cast<std::size_t>(j)] = h_[static_cast<std::size_t>(j + 1)];
        h_[static_cast<std::size_t>(--n_)] = Holding{};
        return true;
    }
    return false;
}

const Piece* PieceBook::pick(const PlayerAgent& a, const PlayerCtx& c) const {
    FH_BEHAVIOUR(piece_walk);
    for (int i = 0; i < n_; ++i) {
        const Piece* p = h_[static_cast<std::size_t>(i)].piece;
        if (p->applies(a, c)) return p;
    }
    return nullptr;
}

}  // namespace fh::game::ai
