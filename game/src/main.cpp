// game/src/main.cpp — fh-game match daemon
//
// One process == one match. Env config (12-factor, matches the club stack's
// conventions):
//   GAME_BIND_ADDRESS (default 0.0.0.0)   GAME_PORT (default 9200)
//   GAME_MATCH_ID (default 1)             GAME_SLOT_COUNT (default 22)
//   GAME_SPEED (default 1; 0 = headless max-speed — calibration/FM mode,
//               DESIGN.md §4: pacing lives HERE, never inside the sim).
//               An admin retunes it live (SPEED 0x31, G4.61): slow motion
//               to 5 %, fast forward to 400 %, pause — the same ticks.
//   JWT_SECRET (required — the club backend's shared HMAC secret)
//
// Wall-clock pacing deliberately uses std::chrono here, outside the sim
// loop; the World itself never sees time except as tick counts.

#include "core/MatchDuration.hpp"
#include "net/WebSocketTransport.hpp"
#include "persistence/FormationStore.hpp"
#include "server/GameServer.hpp"
#include "server/MatchSetup.hpp"
#include "server/Rooms.hpp"
#include "teach/TeachingPlan.hpp"
#include "teach/TeachingServer.hpp"

#include <cstdio>
#include <memory>
#include <cstdlib>
#include <tuple>
#include <string>

namespace {

const char* envOr(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? v : fallback;
}

}  // namespace

int main() {
    using namespace fh::game;

    const char* secret = std::getenv("JWT_SECRET");
    if (!secret || !*secret) {
        std::fprintf(stderr, "fh-game: JWT_SECRET is required\n");
        return 1;
    }

    server::GameServer::Config cfg;
    cfg.match_id   = std::strtoull(envOr("GAME_MATCH_ID", "1"), nullptr, 10);
    cfg.slot_count = static_cast<std::uint8_t>(
        std::atoi(envOr("GAME_SLOT_COUNT", "22")));
    const int speed = std::atoi(envOr("GAME_SPEED", "1"));

    cfg.match_seed = std::strtoull(envOr("GAME_MATCH_SEED", "42"), nullptr, 10);
    std::printf("fh-game: seed=%s\n", envOr("GAME_MATCH_SEED", "42"));

    {
        persistence::DbConfig db;
        db.host = envOr("POSTGRES_HOST", "footballhome_db");
        db.dbname = envOr("POSTGRES_DB", "footballhome");
        db.user = envOr("POSTGRES_USER", "footballhome_user");
        db.password = envOr("POSTGRES_PASSWORD", "");
        server::MatchNames names;
        names.formation_home = envOr("GAME_FORMATION_HOME", "4-4-2");
        names.formation_away = envOr("GAME_FORMATION_AWAY", "4-3-3");
        names.team_home = envOr("GAME_TEAM_HOME", names.team_home.c_str());
        names.team_away = envOr("GAME_TEAM_AWAY", names.team_away.c_str());
        // G4.43: the same loader the match harness uses (server/MatchSetup).
        if (!server::loadMatchFromDb(cfg, db, names, true)) {
            std::fprintf(stderr, "fh-game: the Laws do not allow this match (see above) — not starting\n");
            return 1;
        }
    }
    // Law 7.1: two equal halves of 45 minutes at real time (James, 10/22: "it needs to be real football
    // 90 minutes"), from the Law's row (mig 5378, core::MatchDuration) — never compressed FIFA-style.
    // GAME_HALF_MINUTES set = shorter halves agreed before the start (7.1), a dev choice.
    {
        const char* hm = std::getenv("GAME_HALF_MINUTES");
        cfg.half_length_ticks = (hm && *hm) ? core::MatchDuration::ticksFor(std::atoi(hm))
                                            : core::MatchDuration{cfg.model_params}.halfLengthTicks();
        // Law 7.2 (mig 5379): the half-time interval, for humans playing (GameServer::startInterval).
        cfg.half_time_interval_ticks = core::MatchDuration{cfg.model_params}.intervalTicks();
        std::printf("fh-game: Law 7 halves of %u min, a %u-min interval when humans play\n",
                    cfg.half_length_ticks / (60u * core::kTickRate), cfg.half_time_interval_ticks / (60u * core::kTickRate));
    }

    auth::JwtVerifier verifier{secret};

    net::ws::WebSocketTransport::Config tcfg;
    tcfg.bind_address = envOr("GAME_BIND_ADDRESS", "0.0.0.0");
    tcfg.port = static_cast<std::uint16_t>(std::atoi(envOr("GAME_PORT", "9200")));
    net::ws::WebSocketTransport transport{tcfg, &verifier};

    // Tactics trainer step 2 (server/Rooms.hpp): the live match is room 0; a practice
    // link opens a room of the viewer's own — two PL sides from a goal kick, paused.
    const server::GameServer::Config base = cfg;
    std::uint64_t practice_n = 0;
    auto practice = [&base, &practice_n](const server::PracticeAsk& ask,
                                         net::INetworkTransport& room) -> std::unique_ptr<server::GameServer> {
        if (!base.db) return nullptr;
        server::GameServer::Config pc = base;
        const std::string hn = ask.home.empty() ? base.roster_home.name : ask.home;
        const std::string an = ask.away.empty() ? base.roster_away.name : ask.away;
        if (hn == an) return nullptr;
        auto home = persistence::loadDemoTeam(*base.db, hn);
        auto away = persistence::loadDemoTeam(*base.db, an);
        if (!home || !away) return nullptr;
        for (auto [team, spec] : {std::pair{&*home, &pc.formation_home}, std::pair{&*away, &pc.formation_away}})
            if (!team->formation_code.empty())
                if (auto f = persistence::loadFormation(*base.db, team->formation_code)) *spec = std::move(*f);
        pc.roster_home = std::move(*home);
        pc.roster_away = std::move(*away);
        pc.practice = true;
        pc.half_time_interval_ticks = 0;   // a drill, not a match: no Law 7.2 interval
        pc.goal_kick_team = ask.goal_kick == "home" ? 0 : 1;
        ++practice_n;
        pc.match_id = base.match_id * 1000 + practice_n;
        pc.match_seed = base.match_seed + practice_n;   // each practice match its own noise
        if (ask.concept_id > 0) {
            // The concept clip viewer: this one concept switched on, both sides (game_concept_dials).
            const auto dials = persistence::loadConceptDials(*base.db, ask.concept_id);
            for (const auto& [key, milli] : dials) pc.model_params.setMilli(key, milli);
            std::printf("fh-game: concept room, concept %d: %zu dial(s) on\n", ask.concept_id, dials.size());
        }
        if (ask.teach_plan > 0) {
            // The teaching room (docs/teaching-room.md): the side not taking the goal kick runs
            // a club tactic plan's jobs; both sides line up in the plan's two formations.
            auto plan = teach::loadPlan(*base.db, ask.teach_plan);
            if (!plan) return nullptr;
            const std::uint8_t us = static_cast<std::uint8_t>(1 - pc.goal_kick_team);
            (us == 0 ? pc.roster_home : pc.roster_away).formation_code = plan->us_code;
            (us == 0 ? pc.roster_away : pc.roster_home).formation_code = plan->them_code;
            std::printf("fh-game: teaching room, plan %d (%s v %s)\n", plan->id, plan->us_code.c_str(), plan->them_code.c_str());
            return std::make_unique<teach::TeachingServer>(std::move(pc), room, std::move(*plan), us, ask.zonal);
        }
        return std::make_unique<server::GameServer>(std::move(pc), room);
    };
    server::RoomRouter rooms{transport, cfg, static_cast<std::uint16_t>(speed > 0 ? speed * 100 : 0), practice};

    if (!transport.start()) {
        std::fprintf(stderr, "fh-game: failed to bind %s:%u\n",
                     tcfg.bind_address.c_str(), tcfg.port);
        return 1;
    }

    std::printf("fh-game: match %llu, %u slots, port %u, speed %dx, practice rooms on\n",
                static_cast<unsigned long long>(cfg.match_id),
                cfg.slot_count, transport.boundPort(), speed);
    std::fflush(stdout);  // container logs must see the boot line immediately

    for (;;) rooms.step();
}
