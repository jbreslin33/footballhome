// game/src/server/GameServer.hpp
//
// The match daemon's brain: owns the authoritative World, speaks fh-game.v2
// through an INetworkTransport, and enforces the slot-claim rules. One
// GameServer == one match (per-match daemon orchestration arrives later,
// [v1] pattern).
//
// Flow per tick (driven by the caller — main.cpp paces wall clock OUTSIDE
// the sim, so headless/fast-forward runs need no code change, DESIGN.md §4):
//   transport.poll() → intents land via onMessage → tickOnce() advances the
//   World and broadcasts one SNAPSHOT to every connected client.
//
// Claim rules (G0): every authenticated client gets kCapPlayer|kCapSpectator.
// A slot can be claimed by at most one client; a client may claim multiple
// slots ("human control of 1 or more players" — DESIGN.md §1). Intents for
// unclaimed/foreign slots are dropped silently — the server never trusts a
// client's slot field. [QUAKE]

#pragma once

#include "core/PlayerSkill.hpp"

#include "ai/Brain.hpp"
#include "ai/concepts/Recognize.hpp"
#include "core/ModelParams.hpp"
#include "persistence/FormationStore.hpp"
#include "common/IdTypes.hpp"
#include "core/World.hpp"
#include "net/Codec.hpp"
#include "net/INetworkTransport.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <unordered_map>

namespace fh::game::server {

class GameServer {
public:
    struct Config {
        std::uint64_t match_id   = 1;
        std::uint8_t  slot_count = 22;
        // 6 m/s shared max speed until attributes land (G2).
        std::int32_t  max_speed_mps = 6;
        // 0 = untimed sandbox. The live daemon sets it from Law 7.1
        // (core::MatchDuration, mig 5378; main.cpp).
        std::uint32_t half_length_ticks = 0;
        // Law 7.2 (mig 5379): the half-time interval, taken only when a human holds a slot at the
        // whistle — they get their break; a match of brains alone plays straight on. 0 = never
        // (the harness, tests). The daemon sets it from "law.7.interval_min" (core::MatchDuration).
        std::uint32_t half_time_interval_ticks = 0;
        // Law 8.1 (mig 5381): the teams change ends at half-time. The measuring harness keeps them (its statistics
        // read "home attacks +x"; GAME_CHANGE_ENDS=1 changes them there too).
        bool change_ends = true;
        // Formation shapes (loaded from the club DB by main.cpp); empty =
        // built-ins. Config, not state: loaded once at boot.
        ai::FormationSpec formation_home;
        ai::FormationSpec formation_away;
        // The match's noise seed.
        std::uint64_t match_seed = 0;
        // users.id values holding the admin capability (club authz chain
        // users→admins; loaded at boot by main.cpp).
        std::vector<std::int64_t> admin_user_ids;
        // The teams (names, positions, kits, top speeds). Empty = generic slots.
        persistence::DemoTeam roster_home;
        persistence::DemoTeam roster_away;
        // G4.32: the club DB, for an admin RELOAD_ROSTERS (lineups,
        // attributes, roles, kits edited from the page). Unset = no reload
        // (tests, DB-down boots).
        std::optional<persistence::DbConfig> db;
        std::optional<persistence::DbConfig> plan_db;   // mig 5090: where plans are read (the harness: GAME_PLAN_DB); none = db
        bool report_usage = true;   // mig 5132: write mined-piece usage back after each match (the harness: GAME_REPORT_USAGE=1 only)
        // The physics and player-state numbers (game_model_params); empty = code defaults.
        core::ModelParams model_params;
        // G4.88 (mig 822): the match officials — empty = a 50-rated crew.
        std::vector<persistence::CrewMember> crew;
        std::vector<persistence::Kit> official_kits;   // Law 4.3 (mig 5377): the officials' shirts to pick from
        // G5.35 (2.1): every team a match can be made of (TEAM_LIST).
        std::vector<std::string> team_names;
        std::vector<persistence::ActConcept> acts;   // tactics trainer (mig 1199)
        std::vector<std::pair<std::string, std::string>> state_codes;   // engine state name → game_engine_terms code (the STATES frame)
        // Tactics trainer step 2 (Rooms.hpp): a practice room — whoever is in it runs it
        // (speed, pause, teams), and every match in it starts frozen on a goal kick.
        bool practice = false;
        std::uint8_t goal_kick_team = 1;   // whose goal kick (0 home, 1 away)
        std::uint32_t practice_preroll_ticks = 300;   // 10 s with the taker held: both sides take their shape
    };

    GameServer(Config cfg, net::INetworkTransport& transport);
    virtual ~GameServer() { reportPieceUsage(); }   // mig 5132: the last match's mined-piece usage

    // Advance one tick and broadcast one snapshot. The caller owns pacing.
    void tickOnce();
    // G4.61: sim speed, % of real time (0 = paused). The daemon's loop
    // paces ticks by it; the physics per tick never changes. Admins set
    // it live (SPEED 0x31); everyone watching is told.
    std::uint16_t speedPct() const noexcept { return speed_pct_; }
    void setSpeedPct(std::uint16_t pct);
    // Paused: a snapshot of the frozen world without a tick, so clients'
    // stale-socket watchdogs stay quiet.
    void heartbeat();

    const core::World& world() const noexcept { return world_; }
    // Each slot's decision on the last tick (the brain overlay's read;
    // fh-game-match tallies pass outcomes by it).
    const std::vector<ai::Orders>& lastOrders() const noexcept { return last_orders_; }
    const std::vector<core::MatchEvent>& lastEvents() const noexcept { return last_events_; }
    const ai::Brain& brain() const noexcept { return brain_; }
    void reportPieceUsage();   // mig 5132: this match's mined-piece usage → game_piece_engine_usage (also the harness, after each match)

    // Exposed for tests.
    bool slotClaimedBy(std::uint8_t slot, ClientId client) const;
    bool stepping() const noexcept { return step_stage_ != 0; }

protected:
    // The seam a child room extends (server/TeachingServer, docs/teaching-room.md): one man's
    // orders for this tick, and the concept his label names. The match itself is the brain's
    // answer, untouched — nothing here changes what the live match or a PL practice room plays.
    virtual ai::Orders decide(std::uint8_t slot) { return brain_.ordersFor(slot, world_); }
    // A frame the match itself has no use for (a child room's own, e.g. MIND_WATCH), and the
    // moment after each tick's snapshots have gone out (and each paused heartbeat).
    virtual void onOtherFrame(ClientId, const net::DecodedFrame&) {}
    virtual void afterTick() {}
    virtual std::uint8_t conceptOf(std::uint8_t slot, const ai::Orders& o) const {
        return act_concept_[static_cast<int>(brain_.actOf(slot, world_, o))];
    }
    // G5.35: build the match from cfg_ (formations, rosters) at kick-off.
    void startMatch();
    void applyPlans(ai::FormationSpec& home, ai::FormationSpec& away, core::ModelParams& mp);   // mig 5088
    void applyPieces(core::ModelParams& mp);   // mig 5125: pieces each man does not hold → brain params
    std::string usage_team_[2];   // mig 5132: the clubs whose mined-piece usage the next report covers
    void applyRatings(const core::PlayerSkill& league);   // mig 5093
    // R3 (11/30, a rating for every action): each slot's real rating per technique (mig 5156) + the technique tree, loaded
    // at kick-off; every kick the brain orders is named (ai/concepts/TechniqueOf) and played with his rating for it as an
    // error scale. physics.ratings.techniques = 0 (the default) = off: every kick ×1, as before.
    void applyTechniqueRatings();
    void applyTackles();   // 11/30: each man's tackle success from his real record
    void applySaves();     // 11/30: each keeper's reach for their shot from his real save %
    void applyAerials();   // 11/30: each man's aerial duel share from his real record
    void applyTechniqueEffects(core::ModelParams& mp);   // R3 (11/30): technique ratings → each passer's risk (game_technique_effects)
    std::uint16_t techniqueScale(std::uint8_t slot, const ai::Orders& o) const;
    std::vector<std::map<std::string, int>> tq_rating_;
    std::map<std::string, std::string> tq_parent_;
    bool tq_on_ = false;
    std::vector<std::uint16_t> loft_err_slot_;   // R3 (11/30): each man's lofted-kick error × from his long-ball rating (game_technique_effects loft_err)
    std::uint16_t loft_err_x_ = 1000;   // the lever test: physics.kick.loft_err_x — lofted kicks' error × only, harness only
    std::uint16_t kick_err_x_ = 1000;   // the lever test: physics.kick.err_x — every kick's error ×, harness only
    void practiceStart();   // the goal kick, the pre-roll, then paused
    // Trainer step 3: STEP plays to the next pass, then pauses. 0 = not stepping; 1 = the
    // ball still with its man (or dead), waiting for it to go; 2 = it's travelling.
    std::uint8_t step_stage_ = 0;
    int step_owner_ = -1;
    std::uint64_t step_cap_tick_ = 0;
    void stepWatch();
    void applyOrders(std::uint8_t slot, const ai::Orders& o);
    void onConnect(ClientId id, const auth::JwtClaims& claims);
    void onDisconnect(ClientId id);
    void onMessage(ClientId id, std::span<const std::uint8_t> bytes);

    void handleFrame(ClientId id, const net::DecodedFrame& frame);
    net::Bytes buildSnapshotFrame() const;

protected:
    Config cfg_;
    net::INetworkTransport& transport_;
    core::World world_;
    ai::Brain brain_;
    ai::concepts::Recognizer recognizer_;   // the generated machines' labels (Machines.gen.hpp) — never read by the sim

private:
    // slot → owning client. Absent key = AI-controlled (idle in G0).
    std::unordered_map<std::uint8_t, ClientId> slot_owner_;
    std::uint32_t discipline_sent_ = 0;   // Law 12.4: the World's discipline version last sent (DISCIPLINE)
    net::Bytes disciplineFrame() const;
    std::uint32_t interval_left_ = 0;   // Law 7.2: ticks of the half-time interval left; the World waits
    void startInterval();
    void endInterval();
    bool tickInterval();                // true = the interval ate this tick
    std::uint16_t speed_pct_ = 100;
    std::vector<std::string> slot_names_;   // served via ROSTER frames
    void applyRosters();
    // G4.32: send the TEAMS frame (names + kits) to one client / everyone.
    void sendTeams(ClientId id);
    void broadcastTeams();
    void broadcastRoster();
    // Clients holding the admin capability (granted from the JWT role).
    std::unordered_map<ClientId, bool> admins_;
    // G4.41 brain overlay: each slot's last decision, and who's watching.
    std::vector<ai::Orders> last_orders_;
    std::vector<core::MatchEvent> last_events_;   // the last tick's (tools read them)
    // G4.93: which official's flag is up (OfficialRole index, -1 none), till when.
    static constexpr std::uint64_t kFlagUpTicks = 45;   // 1.5 s
    int flag_official_ = -1;
    std::uint64_t flag_until_tick_ = 0;
    // G5.2: the signal for a ball out — who gave it, what (OfficialSnap bits
    // 1-3), until the ball is played or kSignalTicks. The referee repeats it.
    static constexpr std::uint64_t kSignalTicks = 150;   // 5 s
    static constexpr std::uint64_t kHumanRestartTicks = 300;   // 10 s [FH]
    int signal_official_ = -1;
    std::uint8_t signal_code_ = 0;
    std::uint64_t signal_until_tick_ = 0;
    std::unordered_map<ClientId, bool> brain_watchers_;
    void sendBrain();
protected:
    std::uint8_t act_concept_[ai::kActCount];   // ai::Act → game_concepts id (255 none)
    net::ConceptLegendFrame concept_legend_;
private:
    // Connected clients, for snapshot fan-out. Keyed map (not vector) so
    // disconnect is O(1); iteration order doesn't matter — clients receive
    // identical bytes.
    std::unordered_map<ClientId, bool> clients_;
};

}  // namespace fh::game::server
