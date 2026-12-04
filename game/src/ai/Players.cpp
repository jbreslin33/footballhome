// game/src/ai/Players.cpp — the player layer's shared pieces (G5.22, DESIGN §8.120).
#include "ai/Players.hpp"

#include "ai/DefendingBlock.hpp"
#include "ai/Pieces.hpp"
#include "ai/Possession.hpp"
#include "taxonomy/Behaviour.hpp"

namespace fh::game::ai {

using math::Fixed64;

Role roleOfNumber(int n) {
    if (n == 4 || n == 5) return Role::CB;
    if (n == 2 || n == 3) return Role::FB;
    if (n == 10) return Role::AM;
    if (n == 7 || n == 11) return Role::Wide;
    if (n == 9) return Role::ST;
    return Role::DM;
}

Role roleOfSlot(const std::string& role, int number) {
    if (role == "centre-back") return Role::CB;
    if (role == "full-back" || role == "wing-back") return Role::FB;
    if (role == "single-pivot" || role == "double-pivot" || role == "eight") return Role::DM;
    if (role == "ten") return Role::AM;
    if (role == "wide-forward") return Role::Wide;
    if (role == "nine") return Role::ST;
    return roleOfNumber(number);
}

Fixed64 bandLookup(const Fixed64 (&row)[kBandCount], Fixed64 off) {
    const Fixed64 u = (off - Fixed64::fromInt(5)) / Fixed64::fromInt(10);
    if (u <= Fixed64::zero()) return row[0];
    if (u >= Fixed64::fromInt(kBandCount - 1)) return row[kBandCount - 1];
    const int i = static_cast<int>(u.raw >> Fixed64::FRAC_BITS);
    const Fixed64 f = u - Fixed64::fromInt(i);
    return row[i] + (row[i + 1] - row[i]) * f;
}

namespace {

bool keeperClaims(std::uint8_t slot, const PlayerCtx& c) {
    const auto& P = c.poss.params();
    const auto& w = c.world;
    const auto& ball = w.ball();
    if (!P.keeper_claim || ball.owner || w.restartTeam() != 0xFF || w.outStage() != 0) return false;
    if (w.lastTouchTeam() == c.team.team || (w.theirKickIsShot() && w.keeperShotsOnly())) return false;
    const auto& fr = c.reads.flightRead(w);
    if (!fr.live || slot >= fr.tick.size() || fr.tick[slot] < 0) return false;
    const math::Vec2 at = fr.at[slot];
    const Fixed64 sg = c.team.team == 0 ? Fixed64::one() : -Fixed64::one();   // +1 attacks +x: our goal at -x
    if ((at.x * sg) > -(w.pitchHalfX() - w.pitch().penaltyAreaDepth()) || math::fx_abs(at.y) > w.pitch().penaltyAreaHalfWidth()) return false;
    const int theirs = fr.first[c.team.team ^ 1];
    return theirs < 0 || fr.tick[theirs] < 0 || fr.tick[slot] <= fr.tick[theirs] + P.keeper_claim_margin;
}

bool defendingPhase(Phase p) {
    return p == Phase::DefendingBlock || p == Phase::DefensiveTransition || p == Phase::TheirSetPiece;
}

// Each tick, his state from the ball, his team's assignments and phase.
class Pick final : public PlayerState {
public:
    std::uint8_t id() const override { return 0xFE; }
    const char* name() const override { return "pick"; }
    void execute(PlayerAgent& a, const PlayerCtx& c) const override {
        FH_BEHAVIOUR(pick_one_job_per_man);
        const auto& ball = c.world.ball();
        const std::uint8_t team = c.team.team;
        const PlayerState* next;
        if (ball.owner && *ball.owner == a.slot) next = Possession::onBall();
        // His team's man for the loose ball — a keeper too: the pass back to him,
        // the ball he's first to (else a pass to the keeper rolled into the net).
        else if (c.block.chaser(team) == a.slot) {
            FH_BEHAVIOUR(keeper_goes_for_loose_ball);
            next = (ball.pass_to == a.slot && c.world.lastTouchTeam() == team) ? Possession::receive() : DefendingBlock::chaseBall();
        }
        // The pass is his (G5.98, §8.199): while it is loose he goes to meet it, first on
        // the race read or not — the defender has to win it. Before, only a ball in behind
        // (G5.27) or the team's chaser did; a man the race read put second held shape and
        // walked back to his spot as the ball rolled to where he had stood.
        else if (!ball.owner && ball.pass_to == a.slot && c.world.lastTouchTeam() == team &&
                 c.world.outStage() == 0 && c.world.restartTeam() == 0xFF) {
            FH_BEHAVIOUR(recv_always_meets);
            next = Possession::receive();
        }
        // 12/01 (physics.keeper.claim): their ball dropping into his box — not a strike at goal — that he can take there no later
        // than their first man (+ claim_margin): he comes for it. The block's rule "their pass, their man first: nobody chases"
        // sent him back to set position 0.2 s before a lofted pass dropped 3 m behind him and rolled in (sim v real, 12/01).
        else if (c.world.isKeeper(a.slot) && keeperClaims(a.slot, c)) {
            FH_BEHAVIOUR(keeper_claims_ball_in_his_box);
            next = DefendingBlock::chaseBall();
        }
        else if (c.world.isKeeper(a.slot)) next = Possession::keeper();
        else if (defendingPhase(a.read.phase())) {   // his own read of who has the ball
            // Slice 3 (ai/Pieces.hpp): he walks HIS pieces — the first that applies; none → his instinct, his block spot.
            static const PieceBook kEngine = PieceBook::engineDefault();
            const Piece* p = (c.book ? *c.book : kEngine).pick(a, c);
            next = p ? p->state() : DefendingBlock::holdBlockSpot();
        }
        else next = c.poss.runner(a.slot) ? Possession::attackBox() : c.poss.running(a.slot) ? Possession::runLine() : Possession::support();
        a.machine.change(a, c, next, c.tick);
    }
};
const Pick kPick;

}  // namespace

const PlayerState* playerGlobalState() { return &kPick; }
const PlayerState* playerStartState() { return Possession::support(); }

}  // namespace fh::game::ai
