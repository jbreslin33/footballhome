// game/src/taxonomy/Behaviour.hpp
//
// FH_BEHAVIOUR(<code>) — marks the spot in the engine that DOES a behaviour (game-brains.md §10c slice 1). Replaces
// the `// [behaviour: <code>]` comment of 11/24: a comment proved a behaviour was declared, this proves it exists
// (the code must be a tax::Beh, generated from game_engine_behaviours — no row, no compile) and that it runs (each
// pass counts one hit; fh-game-match writes the counts with GAME_HITS_OUT, scripts/taxonomy/load_hits.py stores
// them, so the taxonomy map can say "built" and "fires in a real 90" from the engine itself, not by hand).
//
// Put it where the behaviour happens: the first line of the function or state that is it, or inside the branch that
// does it — not above an `if` it may not take.
//
// The counters are process-wide bookkeeping, outside the World: never read by the sim, never hashed, so the
// determinism goldens cannot see them. Relaxed atomics: rooms may tick on different threads.

#pragma once

#include "taxonomy/Taxonomy.gen.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>

namespace fh::game::tax {

inline std::array<std::atomic<std::uint64_t>, kBehCount> g_beh_hits{};

inline void hit(Beh b) { g_beh_hits[static_cast<std::size_t>(b)].fetch_add(1, std::memory_order_relaxed); }
inline std::uint64_t hits(Beh b) { return g_beh_hits[static_cast<std::size_t>(b)].load(std::memory_order_relaxed); }
inline void resetHits() { for (auto& h : g_beh_hits) h.store(0, std::memory_order_relaxed); }

// One JSON object: {"<code>": hits, ...} for every behaviour, zeros included (a zero is news: built, never fired).
inline bool writeHitsJson(const char* path, long ticks, int matches) {
    std::FILE* f = std::fopen(path, "w");
    if (!f) return false;
    std::fprintf(f, "{\"ticks\": %ld, \"matches\": %d, \"hits\": {", ticks, matches);
    for (int i = 0; i < kBehCount; ++i)
        std::fprintf(f, "%s\n  \"%s\": %llu", i ? "," : "", kBeh[i].code,
                     static_cast<unsigned long long>(g_beh_hits[static_cast<std::size_t>(i)].load(std::memory_order_relaxed)));
    std::fprintf(f, "\n}}\n");
    std::fclose(f);
    return true;
}

}  // namespace fh::game::tax

#define FH_BEHAVIOUR(code) ::fh::game::tax::hit(::fh::game::tax::Beh::code)
