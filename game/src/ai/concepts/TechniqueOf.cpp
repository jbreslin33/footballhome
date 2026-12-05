// game/src/ai/concepts/TechniqueOf.cpp — see TechniqueOf.hpp.
#include "ai/concepts/TechniqueOf.hpp"

namespace fh::game::ai::concepts {

using core::Action;
using core::Done;
using core::MatchEventType;
using math::Fixed64;

const char* const kTechniqueCodes[] = {
    "throw-in", "restart-corner", "gk-goal-kick", "restart-penalty", "restart-direct-free-kick",
    "shot-placed", "shot-long-range", "shot-first-time",
    "pass-push-short", "pass-leading", "pass-driven-medium", "pass-driven-long", "pass-lofted-long", "pass-chip", "pass-through",
    "pass-one-touch", "pass-switch", "cross-lofted-far-post", "cross-driven-high", "def-clear-foot", "gk-drop-kick",
    "pass-header", "header-attacking", "def-header-clear", "header-flick", "def-aerial-duel", "defending-tackles-and-duels",
    "def-intercept", "defending-interception-and-blocks", "gk-set-save", "gk-dive-save",
};
const int kTechniqueCodeCount = static_cast<int>(sizeof(kTechniqueCodes) / sizeof(kTechniqueCodes[0]));

TechniqueTags techniqueOf(const core::ActionRecord& r, Why why, Fixed64 attack_dir, Fixed64 half_x) {
    TechniqueTags t;
    switch (r.done) {
        case Done::Throw: t.primary = "throw-in"; return t;
        case Done::HeadPass: t.primary = "pass-header"; break;
        case Done::HeadGoal: t.primary = "header-attacking"; break;
        case Done::HeadClear: t.primary = "def-header-clear"; break;
        case Done::HeadNod: t.primary = "header-flick"; break;
        case Done::TackleWon: case Done::TackleLost: t.primary = "defending-tackles-and-duels"; return t;
        case Done::Receive: return t;   // counted by the harness per pass aimed at a mate (StatsBomb's ball receipt), not here
        case Done::Intercept: t.primary = "def-intercept"; return t;
        case Done::Block: t.primary = "defending-interception-and-blocks"; return t;
        case Done::KeeperSave: if (r.on_target) t.primary = r.dive ? "gk-dive-save" : "gk-set-save"; return t;   // on target only (StatsBomb)
        case Done::Kick: break;
    }
    if (r.done != Done::Kick) { if (r.duel) t.second = "def-aerial-duel"; return t; }
    const Fixed64 sg = attack_dir;   // +1 he attacks +x (World::attackDir)
    const Fixed64 dx = half_x - r.from.x * sg, dy = math::fx_abs(r.from.y);
    const Fixed64 to_goal = math::length(math::Vec2{dx, dy});
    if (r.restart == MatchEventType::Corner) { t.primary = "restart-corner"; return t; }
    if (r.restart == MatchEventType::GoalKick) { t.primary = "gk-goal-kick"; return t; }
    if (r.restart == MatchEventType::Penalty) { t.primary = "restart-penalty"; return t; }
    if (r.act == Action::Shot) {
        if (r.restart == MatchEventType::FreeKick) { t.primary = "restart-direct-free-kick"; return t; }
        t.primary = to_goal > Fixed64::fromInt(22) ? "shot-long-range" : "shot-placed";
        if (r.first_time) t.second = "shot-first-time";
        return t;
    }
    if (why == Why::Clear) { t.primary = "def-clear-foot"; return t; }
    if (why == Why::KeeperPunt) { t.primary = "gk-drop-kick"; return t; }
    const bool loft = r.act == Action::LoftedKick;
    if (why == Why::Cross) {
        t.primary = loft && math::fx_abs(r.to.y) > Fixed64::fromFraction(37, 10) ? "cross-lofted-far-post" : "cross-driven-high";
        return t;
    }
    const Fixed64 len = r.carry_m > 0 ? Fixed64::fromInt(r.carry_m) : math::length(math::Vec2{r.to.x - r.from.x, r.to.y - r.from.y});
    if (r.die) t.primary = r.beyond_line ? "pass-through" : "pass-leading";   // through = past their second-last man
    else if (loft) t.primary = len < Fixed64::fromInt(25) ? "pass-chip" : "pass-lofted-long";
    else if (len < Fixed64::fromInt(15)) t.primary = "pass-push-short";
    else if (len < Fixed64::fromInt(30)) t.primary = "pass-driven-medium";
    else t.primary = "pass-driven-long";
    if (r.first_time) t.second = "pass-one-touch";
    else if (math::fx_abs(r.to.y - r.from.y) >= Fixed64::fromInt(35)) t.second = "pass-switch";
    return t;
}

}  // namespace fh::game::ai::concepts
