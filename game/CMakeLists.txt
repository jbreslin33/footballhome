# Football Home Game (v2) — build + tests.
#
# game/DESIGN.md is the source of truth; this file grows with the G0 slices.
# Non-negotiables enforced here as targets land: fixed-point only in the sim
# loop, every slice green via `ctest`, container gate via `make game-deploy`
# (slice G0.5).

cmake_minimum_required(VERSION 3.22)
project(footballhome_game LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra)

# ── game_math — fixed-point core (G0.1) ────────────────────────────────
# Adopted from v1 (archive/sim-2d-v1/src/math) after review: Q32.32
# Fixed64, FixedMath, trig LUTs, deterministic RNG, Vec3. Namespace
# renamed to fh::game::math; behavior byte-identical to v1's goldens.
add_library(game_math STATIC
  src/math/Fixed64.cpp
  src/math/FixedMath.cpp
  src/math/TrigLUT.cpp
)
target_include_directories(game_math PUBLIC src)

# ── game_core — world, tick loop, canonical hash (G0.2) ────────────────
add_library(game_core STATIC
  src/core/World.cpp
  src/core/Officials.cpp
  src/core/CanonicalHash.cpp
)
target_link_libraries(game_core PUBLIC game_math)

# ── game_net — fh-game.v1 codec (G0.3) ─────────────────────────────────
add_library(game_net STATIC
  src/net/Codec.cpp
)
target_link_libraries(game_net PUBLIC game_math)

# ── game_ws — WebSocket transport + JWT auth (G0.4) ─────────────────────
# [v1] RFC 6455 transport (poll(2) event loop) + HMAC-SHA256 JwtVerifier,
# adopted from archive/sim-2d-v1 with the subprotocol rebranded fh-game.v1.
find_package(OpenSSL REQUIRED)
add_library(game_ws STATIC
  src/net/WebSocketFrame.cpp
  src/net/WebSocketHandshake.cpp
  src/net/WebSocketTransport.cpp
  src/auth/JwtVerifier.cpp
)
target_link_libraries(game_ws PUBLIC game_math OpenSSL::Crypto)

# ── game_ai — formations + first team brains (G2) ───────────────────────
add_library(game_ai STATIC
  src/ai/Formation.cpp
  src/ai/Brain.cpp
  src/ai/Reads.cpp
  src/ai/Players.cpp
  src/ai/Possession.cpp
  src/ai/TeamPhase.cpp
  src/ai/DefendingBlock.cpp
  src/ai/Pieces.cpp
  src/ai/concepts/Marking.cpp
  src/ai/concepts/DirectOpponent.cpp
  src/ai/concepts/PressingDistance.cpp
  src/ai/concepts/CoverShadow.cpp
  src/ai/concepts/Machines.cpp
  src/ai/concepts/Recognize.cpp
  src/ai/concepts/TechniqueOf.cpp
  src/ai/concepts/DoubleTeam.cpp
)
target_link_libraries(game_ai PUBLIC game_core)


# Lighthouse Field pitch-placement sweep [FH] — offline planning tool fed by
# game/scripts/export_lighthouse_planner_input.py (no game libraries).
add_executable(fh-field-planner src/tools/field_planner_main.cpp)

# ── game_persistence — boot-time config loads from the club DB (G4.2) ──
# [v1] pattern: pkg-config libpqxx; pre-source_location ABI pin for the
# system libpqxx.
find_package(PkgConfig REQUIRED)
pkg_check_modules(PQXX REQUIRED IMPORTED_TARGET libpqxx)
add_library(game_persistence STATIC
  src/persistence/FormationStore.cpp
)
target_compile_definitions(game_persistence PUBLIC pqxx_have_source_location=0)
target_link_libraries(game_persistence PUBLIC game_ai PkgConfig::PQXX)

# ── game_server + daemon (G0.4) ─────────────────────────────────────────
add_library(game_server STATIC
  src/server/GameServer.cpp
  src/server/Kits.cpp
  src/server/Rooms.cpp
)
target_link_libraries(game_server PUBLIC game_ai game_core game_net game_ws)

# G4.43: the DB → match loader shared by the daemon and the match harness.
add_library(game_match STATIC
  src/server/MatchSetup.cpp
)
target_link_libraries(game_match PUBLIC game_server game_persistence)

# The teaching room (docs/teaching-room.md): a GameServer child that places one side by a
# club tactic plan, solved by the header the club backend shares (shared/tactics). The
# repo keeps it at ../shared; the image build mounts it at /shared (Makefile game-deploy).
if(EXISTS "${CMAKE_SOURCE_DIR}/../shared/tactics/TacticGeometry.hpp")
  set(FH_SHARED_DIR "${CMAKE_SOURCE_DIR}/../shared")
else()
  set(FH_SHARED_DIR "/shared")
endif()
add_library(game_teach STATIC
  src/teach/TeachingPlan.cpp
  src/teach/TeachingServer.cpp
)
target_include_directories(game_teach PUBLIC ${FH_SHARED_DIR})
target_link_libraries(game_teach PUBLIC game_server game_persistence)

add_executable(fh-teach-probe src/tools/teach_probe_main.cpp)
target_link_libraries(fh-teach-probe PRIVATE game_match game_teach)

add_executable(fh-game src/main.cpp)
target_link_libraries(fh-game PRIVATE game_match game_teach)

# G4.43: N full matches of the REAL matchup, loaded from the club DB.
add_executable(fh-game-match src/tools/match_main.cpp)
target_link_libraries(fh-game-match PRIVATE game_match)

# 11/25: one concept's clips built ahead of time (frontend/game-clips/<concept>/, docs/taxonomy-one-system.md).
add_executable(fh-concept-clips src/tools/concept_clips_main.cpp)
target_link_libraries(fh-concept-clips PRIVATE game_match)


# ── tests ──────────────────────────────────────────────────────────────
enable_testing()

function(game_test name)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE game_server game_persistence)
  target_include_directories(${name} PRIVATE tests)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

game_test(test_fixed64)
game_test(test_fixed_math)
game_test(test_trig_lut)
game_test(test_rng_det)
game_test(test_vec3)
game_test(test_world)
game_test(test_ball)
game_test(test_ai_match)
game_test(test_formation_store)
game_test(test_canonical_hash)
game_test(test_determinism_core)
game_test(test_codec)
game_test(test_laws)   # Laws 1-3, 7 and 8 as the engine holds them (migs 5370, 5374, 5375, 5378, 5380)
game_test(test_websocket_frame)
game_test(test_websocket_handshake)
game_test(test_websocket_transport)
game_test(test_jwt_verifier)
game_test(test_game_server)
game_test(test_officials)
game_test(test_restarts)
game_test(test_aerial)
game_test(test_phases)
game_test(test_defending_block)
game_test(test_block)
# No realism gate (James 10/24: "no gate!"): realism is measured and read —
# fh-game-match prints line height, team length, shots, entries — never a
# test that blocks a build.
game_test(test_teaching_room)
target_link_libraries(test_teaching_room PRIVATE game_teach)
game_test(test_marking)
game_test(test_direct_opponent)
game_test(test_pressing_distance)
game_test(test_kits)
game_test(test_cover_shadow)
game_test(test_machines)
game_test(test_double_team)
