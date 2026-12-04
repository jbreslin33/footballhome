// game/src/server/MatchSetup.cpp — see MatchSetup.hpp.

#include "server/MatchSetup.hpp"

#include "core/TeamSize.hpp"

#include <string>
#include <cstdio>
#include <tuple>

namespace fh::game::server {

bool loadMatchFromDb(GameServer::Config& cfg, const persistence::DbConfig& db,
                     const MatchNames& names, bool log) {
    auto say = [log](const char* fmt, auto... args) {
        if (log) std::printf(fmt, args...);
    };
    const char* home_code = names.formation_home.c_str();
    const char* away_code = names.formation_away.c_str();
    const char* th = names.team_home.c_str();
    const char* ta = names.team_away.c_str();
    // Formations come from the club's own `formations` table; DB down or code
    // unknown = loud log + built-in shapes; the sandbox always boots.
    if (auto f = persistence::loadFormation(db, home_code)) {
        cfg.formation_home = std::move(*f);
        say("fh-game: home formation %s (club DB)\n", home_code);
    } else {
        say("fh-game: home formation FALLBACK (built-in)\n");
    }
    if (auto f = persistence::loadFormation(db, away_code)) {
        cfg.formation_away = std::move(*f);
        say("fh-game: away formation %s (club DB)\n", away_code);
    } else {
        say("fh-game: away formation FALLBACK (built-in)\n");
    }
    cfg.admin_user_ids = persistence::loadAdminUserIds(db);
    cfg.db = db;   // G4.32: admin RELOAD_ROSTERS re-reads the teams
    cfg.model_params = persistence::loadModelParams(db);
    cfg.team_names = persistence::loadDemoTeamNames(db);   // G5.35: the matchup dropdowns
    cfg.state_codes = persistence::loadStateCodes(db);   // the clip viewer's brain panel: each man's real state
    cfg.acts = persistence::loadActConcepts(db);   // tactics trainer step 1 (mig 1199)
    say("fh-game: %zu trainer label(s) from game_engine_acts\n", cfg.acts.size());
    // G5.40 (§8.140): the Laws' distances from the club's tactic_restarts (one statement).
    // (The penalty arc is Law 1's since mig 5370 — core::Pitch — not a restart setting.)
    const auto laws = persistence::loadRestartLawsMilli(db);
    for (const auto& [code, key] : {std::pair{"throw_in", "physics.restart.throw_law_m"},
                                    std::pair{"free_kick", "physics.restart.kick_law_m"}})
        if (auto it = laws.find(code); it != laws.end()) cfg.model_params.setMilli(key, it->second);
    say("fh-game: %zu restart law(s) from tactic_restarts\n", laws.size());
    // Direct opponents by position number (game_direct_opponents, mig 694 / 1858): handed to the
    // engine as model params, like the Laws' distances above (ai/concepts/DirectOpponent).
    const auto pairs = persistence::loadDirectPairs(db);
    for (const auto& [a, b] : pairs) cfg.model_params.setMilli("concept.direct.pair_" + std::to_string(a) + "_" + std::to_string(b), 1000);
    say("fh-game: %zu direct-opponent pair(s) from game_direct_opponents\n", pairs.size());
    say("fh-game: %zu physics param(s) loaded\n", cfg.model_params.size());
    if (auto t = persistence::loadDemoTeam(db, th)) {
        cfg.roster_home = std::move(*t);
        say("fh-game: home team %s\n", th);
    }
    if (auto t = persistence::loadDemoTeam(db, ta)) {
        cfg.roster_away = std::move(*t);
        say("fh-game: away team %s\n", ta);
    }
    // Mig 636: a team that names its formation plays it (the PL 15/16 sides
    // their usual shape), over GAME_FORMATION_*.
    for (auto [roster, spec, side] :
         {std::tuple{&cfg.roster_home, &cfg.formation_home, "home"},
          std::tuple{&cfg.roster_away, &cfg.formation_away, "away"}}) {
        if (roster->formation_code.empty()) continue;
        if (auto f = persistence::loadFormation(db, roster->formation_code)) {
            *spec = std::move(*f);
            say("fh-game: %s formation %s (the team's own)\n", side, roster->formation_code.c_str());
        }
    }
    // G4.88: the officials — the pro crew.
    cfg.crew = persistence::loadCrew(db, "pro");
    cfg.official_kits = persistence::loadOfficialKits(db, "pro");   // Law 4.3 (mig 5377)
    say("fh-game: %zu official(s), %zu admin user(s)\n", cfg.crew.size(), cfg.admin_user_ids.size());
    // Law 3.1 (mig 5375): each side 7-11 players, exactly one the goalkeeper — the shape it will play.
    const core::TeamSize law3{cfg.model_params};
    const int per_team = cfg.slot_count / 2;
    bool ok = true;
    for (auto [spec, side] : {std::pair{&cfg.formation_home, "home"}, std::pair{&cfg.formation_away, "away"}}) {
        const ai::FormationSpec& f = spec->valid(static_cast<std::uint8_t>(per_team)) ? *spec : ai::builtinFormation(static_cast<std::uint8_t>(per_team));
        int keepers = 0;
        for (const auto& p : f.positions) keepers += p.keeper ? 1 : 0;
        if (const std::string why = law3.check(per_team, keepers); !why.empty()) {
            std::fprintf(stderr, "fh-game: %s side — %s\n", side, why.c_str());
            ok = false;
        }
    }
    return ok;
}

}  // namespace fh::game::server
