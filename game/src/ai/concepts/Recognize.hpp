// game/src/ai/concepts/Recognize.hpp
//
// THE GENERATED MACHINES' RECOGNITIONS (machine sync plan §6 step 4, owner 2026-11-28: "do best we can and add
// also the state transitions in the machine and the c++ code and sync the page" · "keeping it all in sync and
// fleshed is more important then being correct lol. because we can fix that over time").
//
// Every machine on the 🔀 State machines tab past the hand-written MachineIds 1–16 is generated into
// Machines.gen.hpp (concepts::gen) from the database. This class says, each tick, which state of each of
// them every player is in — best-effort first cuts of each state's "when he enters it" arrow on the page.
// A state with no rule here is simply never entered (the screens show "—"); the owner sculpts them.
//
// LABELS ONLY: the game server runs it after the brain has given every man his orders; nothing in the sim
// reads it, it is not in the match hash, and the harness never runs it — so goldens cannot move. That is why
// its arithmetic may be double (like the server's debug output) rather than Fixed64.

#pragma once

#include "ai/Brain.hpp"
#include "ai/Orders.hpp"
#include "ai/concepts/Machines.hpp"
#include "ai/concepts/Machines.gen.hpp"
#include "core/ModelParams.hpp"
#include "core/World.hpp"

#include <array>
#include <string>
#include <cstdint>
#include <vector>

namespace fh::game::ai::concepts {

// A man's perception profile (docs/game-brains.md §5.1): what the distances in his reads mean to HIM. Every man has
// the defaults (physics.perception.*, mig 5120) until per-player values exist — owner 11/29: "a players perception is
// unique to him" (his striker: "near" is 5 m, so their centre-back at 12 m is "not mine").
struct Perception {
    double reach_m = 20;     // "mine": the nearest of us AND within this of the ball
    double near_m = 15;      // "near" the ball
    double past_m = 2;       // the ball this much nearer our goal than him = past him
    double numbers_m = 15;   // how far round the ball he counts numbers
    double man_m = 5;        // his man within this = tight
    double space_m = 25;     // deepest outfield man to our goal line beyond this = lots of space behind
};

class Recognizer {
public:
    void update(const core::World& w, const Brain& b, const std::vector<Orders>& orders, std::uint64_t tick);
    // A generated machine's state for one man (id = its wire number, gen::kFirst … gen::kLast).
    const MachineState& of(core::SlotIndex slot, int id) const { return st_[slot & 31][static_cast<std::size_t>(id - gen::kFirst)]; }
    void reset() { *this = Recognizer{}; }
    // Each side's board layout (FormationSpec::code, e.g. "4-1-4-1") → its Formation state + version (gen::kFormations).
    void setFormations(const std::string& home, const std::string& away) { board_[0] = home; board_[1] = away; }
    // His perception profile (after reset(); the WHAT HE SEES machines read through it).
    void setPerception(core::SlotIndex slot, const Perception& p) { perc_[slot & 31] = p; }
    // Every man the defaults from physics.perception.* (per-player values next).
    void configurePerception(const core::ModelParams& mp, int slots);

private:
    void set(core::SlotIndex s, int id, std::uint8_t state, std::int16_t other, std::uint64_t tick, std::uint64_t hold = 0);
    std::array<std::array<MachineState, gen::kCount>, 32> st_{};
    // memory across ticks
    int owner_ = -1;                              // who had the ball last tick
    std::array<std::uint64_t, 32> got_at_{};       // tick he last got the ball
    std::array<std::uint64_t, 32> passed_at_{};    // tick the ball last left his feet to a mate
    std::array<int, 32> got_from_{};               // the mate who passed to him last (-1 none)
    std::array<int, 32> passed_to_{};              // the mate he last passed to
    bool init_ = false;
    std::string board_[2];
    std::array<Perception, 32> perc_{};
};

}  // namespace fh::game::ai::concepts
