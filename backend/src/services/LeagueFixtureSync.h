#pragma once
#include <string>
#include "../third_party/json.hpp"

// LeagueFixtureSync — a league season's fixture list, pulled from the
// league's public SportsEngine feed and kept in league_fixtures (mig 488).
//
// Owner 2026-09-28: "we need it in db and refreshed on every access to casa
// section of fh".  So OpponentsController calls refreshLeague("CASA") on
// every GET of the hub and the schedule page, then reads the table.  A pull
// that fails leaves the previous rows in place and records why on the
// source row (last_fetch_ok / last_fetch_note) so the page can say "showing
// the list from <when>".
//
// Where to pull from is data: league_fixture_sources holds the feed system
// and its id per league label + season.  Nothing here knows CASA or APSL.
class LeagueFixtureSync {
public:
    struct Result { bool ok = false; int games = 0; int pages = 0; std::string note; };

    // Refresh every active source of one league label.  Never throws; the
    // returned array has one {source_id, ok, games, note} per source.
    static nlohmann::json refreshLeague(const std::string& leagueLabel);

    // Page loads (owner 12/01 "pages should load w/o … then assemble in
    // later"): starts refreshLeague on its own thread when the label's
    // last try is over kFreshSeconds old and answers at once — the page
    // reads the table as it stands; the top line shows 🟡/🟢/🔴 and the page
    // redraws when the pull changed the fixtures (core/BackgroundSync.h).
    // Returns [] so callers' "fresh this request" flags read false.
    static constexpr int kFreshSeconds = 300;
    static nlohmann::json refreshLeagueInBackground(const std::string& leagueLabel);

    // One source.  Pulls every page, upserts, marks rows the full pull no
    // longer lists (removed_at), and stamps the source row.  system says
    // the feed shape: 'sportsengine' (paged JSON, mig 488), 'teampass_ics'
    // (one iCal file, program_id = its file stem, mig 490), or
    // 'teampass_json' (the TeamPass site's Jumbotron widget data: ONE json
    // with every division's teams and games; program_id is
    // '<leagueSiteId>/<divisionId>', division empty = the whole league.
    // Mig 606, owner 2026-10-19: film "should try to find who home team
    // was playing via fuzzy logic based on schedule" — our own .ics feed
    // carries only Lighthouse's games, this carries the division's.  The
    // endpoint answers only through the scraper proxy, like the TeamPass
    // HTML pages).  Overlap between feeds is deduped in the upsert: one
    // row per league+season+date+pairing, first source in wins.
    static Result refreshSource(long long sourceId, const std::string& programId, const std::string& system = "sportsengine");
};
