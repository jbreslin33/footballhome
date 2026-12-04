// game/src/persistence/FormationStore.cpp — boot-time loads from the club DB.
// G5.23 (DESIGN §8.121): only what the clean game reads — formations, the
// teams (names, positions, kits), the officials, admin ids, the physics
// params, the real benchmarks. Models, demands, concepts, phases and phase
// shapes, direct opponents and made-up player numbers are gone.

#include "persistence/FormationStore.hpp"

#include <pqxx/pqxx>

#include <cstdio>

namespace fh::game::persistence {

using math::Fixed64;
using math::Vec2;

ai::FormationSpec::Pos mapClubPosition(int club_x, int club_y,
                                       bool is_keeper) {
    // See the header for the mapping derivation. fromFraction keeps the
    // conversion exact (integers over 100 / 50).
    ai::FormationSpec::Pos p;
    p.base = Vec2{Fixed64::fromFraction(club_y - 100, 100),
                  Fixed64::fromFraction(club_x - 50, 50)};
    p.keeper = is_keeper;
    return p;
}

std::optional<ai::FormationSpec> loadFormation(const DbConfig& cfg,
                                               const std::string& code) {
    try {
        const std::string conn_str =
            "host=" + cfg.host + " dbname=" + cfg.dbname +
            " user=" + cfg.user + " password=" + cfg.password +
            " connect_timeout=5";
        pqxx::connection conn{conn_str};
        pqxx::work tx{conn};

        // Postgres expands positions_json so the daemon never parses JSON.
        const auto rows = tx.exec_params(
            "SELECT (p->>'x')::int, (p->>'y')::int, p->>'label', coalesce(r.number, 0), coalesce(r.role, '') "
            "FROM formations f CROSS JOIN LATERAL jsonb_array_elements(f.positions_json) p "
            "LEFT JOIN formation_slot_roles r ON r.formation_code = f.code AND r.slot = (p->>'slot')::int "
            "WHERE f.code = $1 "
            "ORDER BY (p->>'slot')::int",
            code);
        if (rows.empty()) return std::nullopt;

        ai::FormationSpec spec;
        spec.code = code;
        spec.positions.reserve(rows.size());
        for (const auto& row : rows) {
            spec.positions.push_back(
                mapClubPosition(row[0].as<int>(), row[1].as<int>(),
                                row[2].as<std::string>() == "GK"));
            spec.positions.back().number = static_cast<std::int16_t>(row[3].as<int>());
            spec.positions.back().role = row[4].as<std::string>();
            spec.positions.back().label = row[2].as<std::string>();
        }
        return spec;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: formation load '%s' failed: %s\n",
                     code.c_str(), e.what());
        return std::nullopt;
    }
}

std::vector<CrewMember> loadCrew(const DbConfig& cfg, const std::string& level) {
    std::vector<CrewMember> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        const auto rows = tx.exec_params(
            "SELECT o.id, o.role, o.name FROM game_officials o JOIN game_official_crews c ON c.id = o.crew_id "
            "WHERE c.level = COALESCE((SELECT level FROM game_official_crews WHERE level = $1 LIMIT 1), 'semipro') "
            "ORDER BY c.id, o.role LIMIT 3",
            level);
        for (const auto& r : rows) {
            CrewMember m;
            const std::string role = r[1].as<std::string>();
            m.role = role == "referee" ? 0 : role == "assistant_1" ? 1 : 2;
            m.name = r[2].as<std::string>();
            for (const auto& a : tx.exec_params(
                     "SELECT attribute, rating FROM game_official_ratings WHERE official_id = $1", r[0].as<int>()))
                m.ratings[a[0].as<std::string>()] = a[1].as<int>();
            out.push_back(std::move(m));
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: officials load failed (a 50-rated crew): %s\n", e.what());
    }
    return out;
}

std::vector<Kit> loadOfficialKits(const DbConfig& cfg, const std::string& level) {
    std::vector<Kit> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_official_kits'").empty()) return out;
        for (const auto& r : tx.exec_params(
                 "SELECT shirt, shorts, socks, trim FROM game_official_kits WHERE level = $1 ORDER BY kit_order", level)) {
            Kit k;
            std::int32_t* part[4] = {&k.shirt, &k.shorts, &k.socks, &k.trim};
            for (int c = 0; c < 4; ++c) {
                if (r[c].is_null()) continue;
                const std::string hex = r[c].as<std::string>();
                if (hex.size() == 7 && hex[0] == '#') *part[c] = static_cast<std::int32_t>(std::stol(hex.substr(1), nullptr, 16));
            }
            out.push_back(k);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: official kits load failed: %s\n", e.what());
    }
    return out;
}

std::vector<std::int64_t> loadAdminUserIds(const DbConfig& cfg) {
    try {
        const std::string conn_str =
            "host=" + cfg.host + " dbname=" + cfg.dbname +
            " user=" + cfg.user + " password=" + cfg.password +
            " connect_timeout=5";
        pqxx::connection conn{conn_str};
        pqxx::work tx{conn};
        const auto rows = tx.exec(
            "SELECT u.id FROM users u JOIN admins a ON a.user_id = u.id");
        std::vector<std::int64_t> out;
        out.reserve(rows.size());
        for (const auto& row : rows) out.push_back(row[0].as<std::int64_t>());
        return out;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: admin-id load failed: %s\n", e.what());
        return {};
    }
}

std::map<std::string, std::int64_t> loadRestartLawsMilli(const DbConfig& cfg) {
    std::map<std::string, std::int64_t> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT to_regclass('tactic_restarts') IS NOT NULL")[0][0].as<bool>())
            for (const auto& r : tx.exec("SELECT code, round(law_m * 1000)::bigint FROM tactic_restarts WHERE law_m IS NOT NULL"))
                out[r[0].as<std::string>()] = r[1].as<std::int64_t>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: tactic_restarts load failed (defaults): %s\n", e.what());
    }
    return out;
}

std::vector<std::string> loadDemoTeamNames(const DbConfig& cfg) {
    std::vector<std::string> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        for (const auto& r : tx.exec("SELECT name FROM game_demo_teams ORDER BY name"))
            out.push_back(r[0].as<std::string>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: game_demo_teams names load failed: %s\n", e.what());
    }
    return out;
}

std::vector<ActConcept> loadActConcepts(const DbConfig& cfg) {
    std::vector<ActConcept> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (!tx.exec("SELECT to_regclass('game_engine_acts') IS NOT NULL")[0][0].as<bool>()) return out;
        for (const auto& r : tx.exec("SELECT a.code, c.id, c.name, c.title FROM game_engine_acts a "
                                     "JOIN game_concepts c ON c.id = a.concept_id ORDER BY a.code"))
            out.push_back(ActConcept{r[0].as<std::string>(), r[1].as<int>(), r[2].as<std::string>(), r[3].as<std::string>()});
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: game_engine_acts load failed: %s\n", e.what());
    }
    return out;
}

std::vector<std::pair<int, int>> loadDirectPairs(const DbConfig& cfg) {
    std::vector<std::pair<int, int>> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (!tx.exec("SELECT to_regclass('game_direct_opponents') IS NOT NULL")[0][0].as<bool>()) return out;
        for (const auto& r : tx.exec("SELECT number, opponent_number FROM game_direct_opponents ORDER BY 1, 2"))
            out.emplace_back(r[0].as<int>(), r[1].as<int>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: game_direct_opponents load failed: %s\n", e.what());
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> loadStateCodes(const DbConfig& cfg) {
    std::vector<std::pair<std::string, std::string>> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (!tx.exec("SELECT EXISTS (SELECT 1 FROM information_schema.columns WHERE table_name = 'game_engine_terms' AND column_name = 'engine_name')")[0][0].as<bool>()) return out;
        for (const auto& r : tx.exec("SELECT engine_name, code FROM game_engine_terms WHERE kind = 'state' AND engine_name IS NOT NULL"))
            out.emplace_back(r[0].as<std::string>(), r[1].as<std::string>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: state codes load failed: %s\n", e.what());
    }
    return out;
}

std::vector<std::pair<std::string, std::int64_t>> loadConceptDials(const DbConfig& cfg, int concept_id) {
    std::vector<std::pair<std::string, std::int64_t>> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (!tx.exec("SELECT to_regclass('game_concept_dials') IS NOT NULL")[0][0].as<bool>()) return out;
        for (const auto& r : tx.exec_params("SELECT param, on_milli FROM game_concept_dials WHERE concept_id = $1 ORDER BY param", concept_id))
            out.emplace_back(r[0].as<std::string>(), r[1].as<std::int64_t>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: game_concept_dials load failed: %s\n", e.what());
    }
    return out;
}

std::optional<DemoTeam> loadDemoTeam(const DbConfig& cfg, const std::string& team_name) {
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        const auto team = tx.exec_params(
            "SELECT id, formation_code, kit_shirt, kit_shorts, kit_socks, kit_trim "
            "FROM game_demo_teams WHERE name = $1",
            team_name);
        if (team.empty()) return std::nullopt;
        DemoTeam out;
        out.name = team_name;
        if (!team[0][1].is_null()) out.formation_code = team[0][1].as<std::string>();
        // '#rrggbb' → 0xRRGGBB (mig 639): the home kit on the team row, then the change kits (mig 1923).
        const auto kitOf = [](const pqxx::row& r, int from) {
            Kit k;
            std::int32_t* part[4] = {&k.shirt, &k.shorts, &k.socks, &k.trim};
            for (int c = 0; c < 4; ++c) {
                if (r[from + c].is_null()) continue;
                const std::string hex = r[from + c].as<std::string>();
                if (hex.size() == 7 && hex[0] == '#') *part[c] = static_cast<std::int32_t>(std::stol(hex.substr(1), nullptr, 16));
            }
            return k;
        };
        out.kits.push_back(kitOf(team[0], 2));
        if (!tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_demo_team_change_kits'").empty())
            for (const auto& r : tx.exec_params(
                     "SELECT shirt, shorts, socks, trim FROM game_demo_team_change_kits WHERE team_id = $1 ORDER BY kit_order",
                     team[0][0].as<int>()))
                out.kits.push_back(kitOf(r, 0));
        if (!tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_demo_team_keeper_kits'").empty())
            for (const auto& r : tx.exec_params(
                     "SELECT shirt, shorts, socks, trim FROM game_demo_team_keeper_kits WHERE team_id = $1 ORDER BY kit_order",
                     team[0][0].as<int>()))
                out.keeper_kits.push_back(kitOf(r, 0));
        // Mig 641: the lineup, not the shirts, decides who starts — index =
        // formation slot (1-11), then the bench by shirt.
        for (const auto& r : tx.exec_params(
                 "SELECT name, COALESCE(position, ''), COALESCE(max_speed_cms, 0) FROM game_demo_players WHERE team_id = $1 "
                 "ORDER BY lineup_slot NULLS LAST, shirt",
                 team[0][0].as<int>())) {
            DemoPlayer p;
            p.name = r[0].as<std::string>();
            p.position = r[1].as<std::string>();
            p.max_speed_cms = r[2].as<std::int32_t>();
            out.players.push_back(std::move(p));
        }
        return out;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: demo team '%s' load failed: %s\n", team_name.c_str(), e.what());
        return std::nullopt;
    }
}

std::optional<TeamPlan> loadTeamPlan(const DbConfig& cfg, const std::string& team_name, const std::string& against) {
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_proc WHERE proname = 'game_team_plan'").empty()) return std::nullopt;   // a DB without plans
        const auto rows = tx.exec_params(
            "SELECT ord, plan, coalesce(spot_x, -1), coalesce(spot_y, -1), coalesce(coach, false), "
            "       coalesce(array_to_string(man_numbers, ','), ''), coalesce(array_to_string(trigger_numbers, ','), ''), "
            "       coalesce(array_to_string(shadow_numbers, ','), ''), coalesce(engage_m, 0)::float8, coalesce(line_shift_m, 0)::float8, "
            "       coalesce(board, '') FROM game_team_plan($1, $2) ORDER BY ord",
            team_name, against);
        if (rows.empty()) return std::nullopt;
        TeamPlan out;
        for (const auto& r : rows) {
            const auto ord = static_cast<std::size_t>(r[0].as<int>());
            if (out.slots.size() <= ord) out.slots.resize(ord + 1);
            out.plan = r[1].as<std::string>();
            const auto nums = [](const std::string& csv) {
                std::vector<int> v;
                std::size_t at = 0;
                while (at < csv.size()) { const auto e = csv.find(',', at); v.push_back(std::stoi(csv.substr(at, e - at))); if (e == std::string::npos) break; at = e + 1; }
                return v;
            };
            PlanSlot ps;
            ps.spot_x = r[2].as<int>(); ps.spot_y = r[3].as<int>(); ps.coach = r[4].as<bool>();
            ps.men = nums(r[5].as<std::string>()); ps.triggers = nums(r[6].as<std::string>()); ps.shadows = nums(r[7].as<std::string>());
            out.slots[ord] = std::move(ps);
            out.engage_m = r[8].as<double>();
            out.line_shift_m = r[9].as<double>();
            out.board = r[10].as<std::string>();
        }
        return out;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: plan for '%s' load failed: %s\n", team_name.c_str(), e.what());
        return std::nullopt;
    }
}

std::vector<std::map<std::string, int>> loadTeamRatings(const DbConfig& cfg, const std::string& team_name) {
    std::vector<std::map<std::string, int>> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_proc WHERE proname = 'game_team_ratings'").empty()) return out;
        for (const auto& r : tx.exec_params("SELECT ord, attribute, rating FROM game_team_ratings($1)", team_name)) {
            const auto ord = static_cast<std::size_t>(r[0].as<int>());
            if (out.size() <= ord) out.resize(ord + 1);
            out[ord][r[1].as<std::string>()] = r[2].as<int>();
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: ratings for '%s' load failed: %s\n", team_name.c_str(), e.what());
    }
    return out;
}

std::vector<std::map<std::string, int>> loadTeamTechniqueRatings(const DbConfig& cfg, const std::string& team_name, bool in_role) {
    std::vector<std::map<std::string, int>> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_demo_player_techniques'").empty()) return out;
        for (const auto& r : tx.exec_params(
                 "WITH men AS (SELECT p.team_id, p.shirt, row_number() OVER (ORDER BY p.lineup_slot NULLS LAST, p.shirt)::int - 1 AS o "
                 "             FROM game_demo_players p JOIN game_demo_teams t ON t.id = p.team_id WHERE t.name = $1) "
                 + std::string(in_role ? "SELECT m.o, g.code, r.role_rating " : "SELECT m.o, g.code, r.rating ") +
                 "FROM men m JOIN game_demo_player_techniques r ON r.team_id = m.team_id AND r.shirt = m.shirt "
                 "JOIN game_techniques g ON g.id = r.technique_id" + std::string(in_role ? " WHERE r.role_rating IS NOT NULL" : ""), team_name)) {
            const auto ord = static_cast<std::size_t>(r[0].as<int>());
            if (out.size() <= ord) out.resize(ord + 1);
            out[ord][r[1].as<std::string>()] = r[2].as<int>();
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: technique ratings for '%s' load failed: %s\n", team_name.c_str(), e.what());
    }
    return out;
}

std::map<std::string, std::string> loadTechniqueParents(const DbConfig& cfg) {
    std::map<std::string, std::string> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_techniques'").empty()) return out;
        for (const auto& r : tx.exec("SELECT g.code, p.code FROM game_techniques g JOIN game_techniques p ON p.id = g.parent_id"))
            out[r[0].as<std::string>()] = r[1].as<std::string>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: technique tree load failed: %s\n", e.what());
    }
    return out;
}

std::vector<int> loadTeamTechniqueSuccess(const DbConfig& cfg, const std::string& team_name, const std::string& code, int toward_pct, int shrink) {
    std::vector<int> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_demo_player_techniques'").empty()) return out;
        for (const auto& r : tx.exec_params(
                 "WITH men AS (SELECT p.team_id, p.shirt, row_number() OVER (ORDER BY p.lineup_slot NULLS LAST, p.shirt)::int - 1 AS o "
                 "             FROM game_demo_players p JOIN game_demo_teams t ON t.id = p.team_id WHERE t.name = $1) "
                 "SELECT m.o, round(10 * (sum(r.success_pct * r.n) + $3::numeric * $4::int) / (sum(r.n) + $4::int))::int FROM men m "
                 "JOIN game_demo_player_techniques r ON r.team_id = m.team_id AND r.shirt = m.shirt "
                 "JOIN game_techniques g ON g.id = r.technique_id WHERE g.code = ANY(string_to_array($2, ',')) AND r.success_pct IS NOT NULL "
                 "GROUP BY m.o",
                 team_name, code, toward_pct, shrink)) {
            const auto ord = static_cast<std::size_t>(r[0].as<int>());
            if (out.size() <= ord) out.resize(ord + 1, -1);
            out[ord] = r[1].as<int>();
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: %s records for '%s' load failed: %s\n", code.c_str(), team_name.c_str(), e.what());
    }
    return out;
}

std::vector<TechniqueEffect> loadTechniqueEffects(const DbConfig& cfg) {
    std::vector<TechniqueEffect> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_technique_effects'").empty()) return out;
        for (const auto& r : tx.exec("SELECT t.code, e.effect, round(e.per_point * 1000)::bigint, round(e.delta_min * 1000)::bigint, "
                                     "round(e.delta_max * 1000)::bigint FROM game_technique_effects e JOIN game_techniques t ON t.id = e.technique_id "
                                     "ORDER BY t.code, e.effect"))
            out.push_back(TechniqueEffect{r[0].as<std::string>(), r[1].as<std::string>(), r[2].as<std::int64_t>(),
                                          r[3].is_null() ? INT64_MIN : r[3].as<std::int64_t>(), r[4].is_null() ? INT64_MAX : r[4].as<std::int64_t>()});
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: technique effects load failed: %s\n", e.what());
    }
    return out;
}

std::vector<std::pair<int, int>> loadMissingPieces(const DbConfig& cfg, const std::string& team_name) {
    std::vector<std::pair<int, int>> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_proc WHERE proname = 'game_team_missing_pieces'").empty()) return out;
        for (const auto& r : tx.exec_params("SELECT ord, concept_id FROM game_team_missing_pieces($1)", team_name))
            out.emplace_back(r[0].as<int>(), r[1].as<int>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: pieces for '%s' load failed: %s\n", team_name.c_str(), e.what());
    }
    return out;
}

std::map<std::string, std::int64_t> loadPlanVars(const DbConfig& cfg, const std::string& team_name) {
    std::map<std::string, std::int64_t> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_class_vars'").empty()) return out;
        for (const auto& r : tx.exec_params(
                 "WITH RECURSIVE chain AS ("
                 "  SELECT c.id, c.parent_id, 0 AS depth FROM game_classes c JOIN game_demo_teams t ON t.plan_class_id = c.id WHERE t.name = $1"
                 "  UNION ALL SELECT p.id, p.parent_id, chain.depth + 1 FROM game_classes p JOIN chain ON p.id = chain.parent_id WHERE chain.depth < 10) "
                 "SELECT DISTINCT ON (v.var) v.var, round((v.value #>> '{}')::numeric * 1000)::bigint "
                 "FROM game_class_vars v JOIN chain ON chain.id = v.class_id "
                 "WHERE v.position = '' AND v.against = '' AND jsonb_typeof(v.value) = 'number' ORDER BY v.var, chain.depth",
                 team_name))
            out[r[0].as<std::string>()] = r[1].as<std::int64_t>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: plan vars for '%s' load failed: %s\n", team_name.c_str(), e.what());
    }
    return out;
}

std::optional<PressProfile> loadPressProfile(const DbConfig& cfg, const std::string& team_name) {
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_team_press_profiles'").empty()) return std::nullopt;
        const auto r = tx.exec_params("SELECT round(p.engage_m * 1000)::bigint, round(p.stand_off_x * 1000)::bigint "
                                      "FROM game_team_press_profiles p JOIN game_demo_teams t ON t.id = p.team_id WHERE t.name = $1", team_name);
        if (r.empty()) return std::nullopt;
        return PressProfile{r[0][0].as<std::int64_t>(), r[0][1].as<std::int64_t>()};
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: press profile for '%s' load failed: %s\n", team_name.c_str(), e.what());
        return std::nullopt;
    }
}

std::vector<EnginePiece> loadEnginePieces(const DbConfig& cfg, const std::string& team_name) {
    std::vector<EnginePiece> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_proc WHERE proname = 'game_team_engine_pieces'").empty()) return out;
        for (const auto& r : tx.exec_params("SELECT their_role, zone, lane, moment, action, coalesce(our_role, -1), p_milli "
                                            "FROM game_team_engine_pieces($1)", team_name))
            out.push_back(EnginePiece{r[0].as<int>(), r[1].as<int>(), r[2].as<int>(), r[3].as<int>(),
                                      r[4].as<std::string>() == "hold", r[5].as<int>(), r[6].as<int>(), r[4].as<std::string>() == "less"});
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: engine pieces for '%s' load failed: %s\n", team_name.c_str(), e.what());
    }
    return out;
}

void addPieceUsage(const DbConfig& cfg, const std::string& team_name, const std::vector<PieceUsage>& rows) {
    if (rows.empty()) return;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_piece_engine_usage'").empty()) return;
        for (const auto& u : rows)
            tx.exec_params("INSERT INTO game_piece_engine_usage (team_id, their_role, zone, lane, moment, action, our_role, chances, fired, won_back, matches) "
                           "SELECT id, $2, $3, $4, $5, $6, $7, $8, $9, $10, 1 FROM game_demo_teams WHERE name = $1 "
                           "ON CONFLICT (team_id, their_role, zone, lane, moment, action, our_role) DO UPDATE SET "
                           "chances = game_piece_engine_usage.chances + EXCLUDED.chances, fired = game_piece_engine_usage.fired + EXCLUDED.fired, "
                           "won_back = game_piece_engine_usage.won_back + EXCLUDED.won_back, matches = game_piece_engine_usage.matches + 1, updated_at = now()",
                           team_name, u.their_role, u.zone, u.lane, u.moment, std::string(u.hold ? "hold" : u.less ? "less" : "go"), u.our_role,
                           static_cast<std::int64_t>(u.chances), static_cast<std::int64_t>(u.fired), static_cast<std::int64_t>(u.won));
        tx.commit();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: piece usage for '%s' write failed: %s\n", team_name.c_str(), e.what());
    }
}

std::vector<RatingEffect> loadRatingEffects(const DbConfig& cfg) {
    std::vector<RatingEffect> out;
    try {
        pqxx::connection conn{"host=" + cfg.host + " dbname=" + cfg.dbname + " user=" + cfg.user +
                              " password=" + cfg.password + " connect_timeout=5"};
        pqxx::work tx{conn};
        if (tx.exec("SELECT 1 FROM pg_tables WHERE tablename = 'game_rating_effects'").empty()) return out;
        const bool centres = !tx.exec("SELECT 1 FROM pg_views WHERE viewname = 'game_rating_centres'").empty();
        for (const auto& r : tx.exec(centres
                 ? "SELECT e.attribute, e.field, round(e.per_point * 1000)::bigint, round(coalesce(c.centre, 70) * 1000)::bigint, "
                   "       round(e.delta_min * 1000)::bigint, round(e.delta_max * 1000)::bigint "
                   "FROM game_rating_effects e LEFT JOIN game_rating_centres c ON c.attribute = e.attribute"
                 : "SELECT attribute, field, round(per_point * 1000)::bigint, 70000::bigint, NULL::bigint, NULL::bigint FROM game_rating_effects"))
            out.push_back(RatingEffect{r[0].as<std::string>(), r[1].as<std::string>(), r[2].as<std::int64_t>(), r[3].as<std::int64_t>(),
                                       r[4].is_null() ? INT64_MIN : r[4].as<std::int64_t>(), r[5].is_null() ? INT64_MAX : r[5].as<std::int64_t>()});
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: rating effects load failed: %s\n", e.what());
    }
    return out;
}

core::ModelParams loadModelParams(const DbConfig& cfg) {
    core::ModelParams out;
    try {
        const std::string conn_str =
            "host=" + cfg.host + " dbname=" + cfg.dbname +
            " user=" + cfg.user + " password=" + cfg.password +
            " connect_timeout=5";
        pqxx::connection conn{conn_str};
        pqxx::work tx{conn};
        for (const auto& r : tx.exec(
                 "SELECT owner || '.' || code || '.' || param, round(value * 1000)::bigint "
                 "FROM game_model_params"))
            out.setMilli(r[0].as<std::string>(), r[1].as<std::int64_t>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: game_model_params load failed (class defaults): %s\n", e.what());
    }
    // The Laws' measures (mig 5370, Law 1 the pitch): "law.<number>.<code>", read by core::Pitch.
    try {
        const std::string conn_str =
            "host=" + cfg.host + " dbname=" + cfg.dbname +
            " user=" + cfg.user + " password=" + cfg.password +
            " connect_timeout=5";
        pqxx::connection conn{conn_str};
        pqxx::work tx{conn};
        for (const auto& r : tx.exec(
                 "SELECT 'law.' || l.number || '.' || m.code, round(m.value * 1000)::bigint "
                 "FROM game_law_measures m JOIN game_ref_laws l ON l.id = m.law_id WHERE m.value IS NOT NULL"))   // NULL = a range the Law sets that we do not model
            out.setMilli(r[0].as<std::string>(), r[1].as<std::int64_t>());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: game_law_measures load failed (the Laws' own numbers): %s\n", e.what());
    }
    return out;
}

std::vector<Benchmark> loadBenchmarks(const DbConfig& cfg, const std::string& level) {
    try {
        const std::string conn_str =
            "host=" + cfg.host + " dbname=" + cfg.dbname +
            " user=" + cfg.user + " password=" + cfg.password +
            " connect_timeout=5";
        pqxx::connection conn{conn_str};
        pqxx::work tx{conn};
        std::vector<Benchmark> out;
        for (const auto& r : tx.exec_params(
                 "SELECT b.metric, m.label, m.unit, b.competition, b.season, s.title, b.matches, b.value::float8 "
                 "FROM game_benchmarks b JOIN game_benchmark_metrics m ON m.code = b.metric "
                 "JOIN game_sources s ON s.id = b.source_id WHERE b.level = $1 ORDER BY b.id", level)) {
            Benchmark b;
            b.metric = r[0].as<std::string>(); b.label = r[1].as<std::string>(); b.unit = r[2].as<std::string>();
            b.competition = r[3].as<std::string>(); b.season = r[4].as<std::string>(); b.source = r[5].as<std::string>();
            b.matches = r[6].as<int>(); b.value = r[7].as<double>();
            out.push_back(std::move(b));
        }
        return out;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fh-game: benchmark load failed: %s\n", e.what());
        return {};
    }
}

}  // namespace fh::game::persistence
