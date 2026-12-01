#pragma once
#include <optional>
#include <string>
#include <vector>

class Database;

// ────────────────────────────────────────────────────────────────────────────
// MensTeamColumns — read-side model for `mens_team_columns` joined to
// `teams` (label falls back to teams.name when the column row leaves
// `label` NULL).
//
// loadAll() returns every configured column ordered by sort_order — that
// ordering is what the dashboard renders left-to-right.  findByTeamId() is
// used by the assign endpoint to look up the mutex_group for the target
// team and to confirm the team is actually rendered as a column (we 404
// otherwise so a stale UI never writes assignments for retired columns).
//
// `mutexGroup` empty string = no mutex constraint.
// `maxRoster` exposed via (`maxRoster`, `hasMaxRoster`) because 0 is a
// valid roster cap distinct from NULL.
// ────────────────────────────────────────────────────────────────────────────
class MensTeamColumns {
public:
    struct Column {
        int         teamId       = 0;
        std::string label;
        std::string shortLabel;   // falls back to label when short_label is NULL
        int         sortOrder    = 0;
        std::string color;
        std::string mutexGroup;   // "" = no mutex
        int         maxRoster    = 0;
        bool        hasMaxRoster = false;
        int         fieldSize    = 0;      // players per side (7 = 7v7); see hasFieldSize
        bool        hasFieldSize = false;  // teams.field_size NULL = unknown format
        // League the team is registered in (division → season → league,
        // migration 342). 0 / "" when the team has no division. Drives
        // which roster statuses the column's dropdown offers.
        int         leagueId     = 0;
        std::string leagueName;
        // teams.league_roster (mig 1007): false = no league roster, so the
        // #teams Roster pill leaves the column out (youth U19).
        bool        leagueRoster = true;
        // teams.team_pill_fold_into_id (mig 1010): the Team pill shows this
        // team's men as that team's CALL-UP POOL, not as a column. 0 = none.
        int         teamPillFoldInto = 0;
        // teams.not_on_roster_home (mig 1037): the Roster pill lists the
        // board's members on no league roster under this column.
        bool        notOnRosterHome = false;
        // Match-day squad (mig 760): teams.matchday_squad_size, NULL =
        // field_size + 9 (20 for 11v11). 0 = unknown format.
        int         matchdaySquad = 0;
        // teams.board_row (mig 3107): which row of the #teams board the
        // column sits on (1 = top; NULL reads as 1).
        int         boardRow = 1;
        // teams.registration_template_id (mig 5236): the registration
        // message the column header's 📝 button sends to anyone (link
        // filled server-side). Empty label = the team has none.
        std::string regLabel;
        std::string regSubject;
        std::string regBody;
    };

    // domain param scopes every query.  Default 'mens' keeps existing
    // call-sites working; boys/girls pass their own domain string.
    explicit MensTeamColumns(std::string domain = "mens");

    // includeInactive: when true, drops the `is_active = true` gate so
    // retired/paused teams still render as columns (used by the Teams
    // screen's Active/Inactive pill). board_sort_order IS NOT NULL still
    // applies either way — a team with no configured column position has
    // nothing to render regardless of active state.
    std::vector<Column> loadAll(bool includeInactive = false);

    std::optional<Column> findByTeamId(int teamId);

    const std::string& domain() const { return domain_; }

private:
    Database*   db_;
    std::string domain_;
};
