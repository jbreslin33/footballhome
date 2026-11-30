#include "RsvpBoard.h"
#include "../services/MagicLinkService.h"
#include "../core/Crypto.h"
#include <set>

#include <algorithm>
#include <sstream>
#include <utility>

#include "../database/Database.h"

using nlohmann::json;

namespace {

std::string pgIntArray(const std::vector<long long>& ids) {
    std::ostringstream out;
    out << '{';
    for (size_t i = 0; i < ids.size(); ++i) { if (i) out << ','; out << ids[i]; }
    out << '}';
    return out.str();
}

json textOrNull(const pqxx::row& row, const char* col) {
    return row[col].is_null() ? json(nullptr) : json(std::string(row[col].c_str()));
}

// Shared CTEs.  $1 = section code ('' = any section), $2 = window start
// ('' = all time), $3 = int[] team scope ('{}' = every team), $4 = person
// filter (0 = everyone), $5 = kind bucket ('all' | 'games' | 'practices';
// intrasquads count as games, same as #reports).
//
//   tm       active board teams in the section, each with its release
//            window end (one function call per team, not per event).
//            A section with schedule_section_id set borrows that
//            section's teams — Girls play on the Boys teams (mig 361).
//   roster   (player, team) pairs.  Boys/Girls split on an active LA
//            membership in a girls programme, since the teams are shared.
//   expected (player, event) pairs the player owed an answer to.  The
//            floor is the first RSVP ever recorded, so "all time" does not
//            count events from before FH RSVPs existed.
// tm / roster / expected are MATERIALIZED: without it Postgres inlined
// `tm` into the week-events join and re-ran its window-end function per
// fh_events row — 31 s for the Men's board (2026-09-25).
const char* kBaseCtes = R"SQL(
    sec AS (
      SELECT cs.code, COALESCE(cs.schedule_section_id, cs.id) AS team_section_id
        FROM club_sections cs
       WHERE $1 = '' OR cs.code = $1
    ), epoch AS (
      SELECT COALESCE(min(responded_at), now()) AS t FROM fh_event_rsvps
    ), tm AS MATERIALIZED (
      -- window_end AND the weekday early-open inputs are computed ONCE
      -- per team here: the expected CTE below evaluates its posted
      -- check per (person x event) row, and a function call there
      -- (fh_event_posted walks weeks internally) piled queries into
      -- minutes on 10/21.  Pure arithmetic per row only.
      SELECT DISTINCT t.id, t.name, t.label, t.board_sort_order, t.games_need_roster,
             fh_schedule_window_end(t.club_id, t.club_section_id, now()) AS window_end,
             pol.weekday_game_notice_days AS notice_days,
             COALESCE(pol.time_zone, 'America/New_York') AS tzname
        FROM teams t
        LEFT JOIN LATERAL fh_schedule_policy(t.club_id, t.club_section_id, now()) pol ON true
        JOIN sec ON sec.team_section_id = t.club_section_id
       WHERE t.is_active AND (t.board_sort_order IS NOT NULL OR t.rsvp_board)
         AND ($3::int[] = '{}' OR t.id = ANY($3::int[]))
    ), girl AS (
      SELECT DISTINCT plm.person_id
        FROM person_la_memberships plm
        JOIN leagueapps_programs lp ON lp.program_id = plm.la_program_id
       WHERE plm.ended_at IS NULL AND lp.category = 'girls'
    ), roster AS MATERIALIZED (
      -- Everyone who owes an answer on a board team (owner 2026-09-25: "i
      -- need to be able to remind coaches and staff. just like anyone
      -- else"): rostered players (role rank 2), the team's live coaches
      -- (rank 1), and club staff (mig 430, rank 3) for every board team of
      -- their club.  role_rank picks the label on an event a dual-role
      -- person reaches more than one way — coaching beats playing.
      SELECT tp.person_id, tp.team_id, tp.joined_at, 2 AS role_rank, tp.invite_only AS practice_only
        FROM team_persons tp
        JOIN tm ON tm.id = tp.team_id
        LEFT JOIN roster_statuses rs ON rs.id = tp.roster_status_id
        LEFT JOIN squad_statuses ss ON ss.id = tp.squad_status_id
       WHERE tp.removed_at IS NULL
         -- 📄 paper spot (mig 619): owes no answer.  A youth player not On
         -- Roster still owes practices (mig 899).  A Team pill group decides
         -- for itself: Practice Squad owes practices, Inactive owes nothing.
         -- mig 1520: per section (men's Practice Squad owes no practices).
         AND CASE WHEN ss.id IS NOT NULL THEN fh_squad_owes_practice(ss.id, tp.team_id)
                  ELSE NOT tp.invite_only OR tm.games_need_roster END
         -- League-Suspended rows stay (mig 1077): owe practices; the per-event
         -- fh_event_suspended check below skips the games.
         AND ($4::int = 0 OR tp.person_id = $4::int)
         -- Girls play on boys teams (club_sections.schedule_section_id), so
         -- Boys is the whole team and Girls is a girls-only lens on it —
         -- the same split the #teams boards use.  Boys used to drop the
         -- girls, so a U8 Travel tile read 5/1/1 for an 11-player team
         -- (owner 2026-09-24: "there should be 11 players on team right?").
         AND ($1 <> 'G' OR EXISTS (SELECT 1 FROM girl g WHERE g.person_id = tp.person_id))
      UNION ALL
      SELECT c.person_id, tc.team_id, tc.started_at, 1, false
        FROM team_coaches tc
        JOIN coaches c ON c.id = tc.coach_id
        JOIN tm ON tm.id = tc.team_id
       WHERE tc.ended_at IS NULL
         AND ($4::int = 0 OR c.person_id = $4::int)
      UNION ALL
      SELECT cs.person_id, tm.id, cs.started_at, 3, false
        FROM club_staff cs
        JOIN teams t ON t.club_id = cs.club_id
        JOIN tm ON tm.id = t.id
       WHERE cs.ended_at IS NULL
         AND ($4::int = 0 OR cs.person_id = $4::int)
    ), cand AS MATERIALIZED (
      -- Roster × the team's events, cut by the plain date / window tests
      -- FIRST.  The per-person checks below are functions; run on the raw
      -- roster × every event a team ever had (~776k rows for one card on
      -- 11/11) they took a roll call to 15–40 s.  Same rows out.
      SELECT r.person_id, r.team_id, r.role_rank, fe.id AS fh_event_id, fe.kind, fe.opponent,
             fe.fh_notes, ge.starts_at, ge.ends_at
        FROM roster r
        JOIN tm ON tm.id = r.team_id
        JOIN fh_event_teams fet ON fet.team_id = r.team_id
        JOIN fh_events fe ON fe.id = fet.fh_event_id
                         AND fe.kind IN ('practice','match','intrasquad')
                         AND ($5 = 'all' OR ($5 = 'games') = (fe.kind IN ('match','intrasquad')))
        JOIN gcal_events ge ON ge.id = fe.gcal_event_id
        CROSS JOIN epoch
       WHERE ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
         AND ge.starts_at >= GREATEST(r.joined_at, epoch.t,
                                      COALESCE(NULLIF($2,'')::timestamptz, '-infinity'))
         AND (ge.starts_at < tm.window_end
              -- mig 627: an early-opened weekday game is expected too
              OR (fe.kind = 'match' AND tm.notice_days IS NOT NULL
                  AND extract(isodow FROM ge.starts_at AT TIME ZONE tm.tzname) BETWEEN 1 AND 5
                  AND now() >= ge.starts_at - make_interval(days => tm.notice_days::int)))
         AND NOT (r.practice_only AND fe.kind <> 'practice')
      UNION ALL
      -- 🔁 Covering it / 🟢 its slot is their session (migs 1640, 1643): owes
      -- it like its coach, filed under the event's first board team.  The
      -- window first (OFFSET 0 keeps it apart), then who those coaches are.
      SELECT xc.person_id, w.team_id, 1, w.id, w.kind, w.opponent, w.fh_notes, w.starts_at, w.ends_at
        FROM (SELECT fe.id, fe.kind, fe.opponent, fe.fh_notes, ge.starts_at, ge.ends_at, ft.team_id
                FROM fh_events fe
                JOIN gcal_events ge ON ge.id = fe.gcal_event_id
                JOIN LATERAL (SELECT fet.team_id FROM fh_event_teams fet JOIN tm ON tm.id = fet.team_id
                               WHERE fet.fh_event_id = fe.id ORDER BY fet.team_id LIMIT 1) ft ON true
                JOIN tm ON tm.id = ft.team_id
                CROSS JOIN epoch
               WHERE fe.kind IN ('practice','match','intrasquad')
                 AND ($5 = 'all' OR ($5 = 'games') = (fe.kind IN ('match','intrasquad')))
                 AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
                 AND ge.starts_at >= GREATEST(epoch.t, COALESCE(NULLIF($2,'')::timestamptz, '-infinity'))
                 AND ge.starts_at < tm.window_end
              OFFSET 0) w
        CROSS JOIN LATERAL fh_event_extra_coaches(w.id) xc
       WHERE ($4::int = 0 OR xc.person_id = $4::int)
    ), expected AS MATERIALIZED (
      SELECT c.person_id, c.fh_event_id, c.kind, c.opponent,
             c.fh_notes, c.starts_at, c.ends_at,
             -- Coaching beats playing for the label, except a coach who
             -- also plays on this event's team counts as a PLAYER unless
             -- they chose Coaching only (mig 688).
             CASE WHEN MIN(c.role_rank) = 1 AND fh_event_counts_as_player(c.fh_event_id, c.person_id) THEN 2
                  ELSE MIN(c.role_rank) END AS role_rank
        FROM cand c
       WHERE
         -- Call-up-gated team (mig 605): rostered players owe nothing on
         -- its games — only invited ones do (next branch).  The coach and
         -- staff hats (role_rank 1/3) keep every game.
             NOT (c.role_rank = 2 AND fh_team_callup_only(c.team_id))
         -- A coach owes only the practices on their schedule (mig 955) —
         -- and no games when it is practices only (a volunteer, mig 1224).
         AND NOT (c.role_rank = 1
                  AND fh_coach_off_schedule(c.person_id, c.team_id, c.fh_event_id))
         -- ⛔ Suspended for this GAME owes nothing (mig 1077); practices normal.
         AND NOT fh_event_suspended(c.fh_event_id, c.person_id)
         -- An injured player (person_injuries, mig 510) owes no answer
         -- while it lasts — nothing unanswered, so no reminder — but an
         -- answer they do give still counts.  The player hat only.
         AND NOT (c.role_rank = 2
                  AND fh_person_injured_at(c.person_id, c.starts_at)
                  AND NOT EXISTS (SELECT 1 FROM fh_event_rsvps irv
                                   WHERE irv.fh_event_id = c.fh_event_id AND irv.person_id = c.person_id))
       GROUP BY c.person_id, c.fh_event_id, c.kind, c.opponent, c.fh_notes, c.starts_at, c.ends_at
      UNION
      -- Invited players (fh_event_invites — youth club-pass call-ups and
      -- call-up-gated squads, mig 605) owe an answer like any rostered
      -- player, so the board's tiles count them and REMIND reaches them.
      SELECT DISTINCT i.person_id, fe.id, fe.kind, fe.opponent,
             fe.fh_notes, ge.starts_at, ge.ends_at, 2 AS role_rank
        FROM fh_event_invites i
        JOIN fh_events fe ON fe.id = i.fh_event_id
                         AND fe.kind IN ('practice','match','intrasquad')
                         AND ($5 = 'all' OR ($5 = 'games') = (fe.kind IN ('match','intrasquad')))
        JOIN gcal_events ge ON ge.id = fe.gcal_event_id
        JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
        JOIN tm ON tm.id = fet.team_id
        CROSS JOIN epoch
       WHERE i.revoked_at IS NULL
         AND ($4::int = 0 OR i.person_id = $4::int)
         AND ($1 <> 'G' OR EXISTS (SELECT 1 FROM girl g WHERE g.person_id = i.person_id))
         AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
         AND ge.starts_at >= GREATEST(i.created_at, epoch.t,
                                      COALESCE(NULLIF($2,'')::timestamptz, '-infinity'))
         AND (ge.starts_at < tm.window_end
              -- mig 627: an early-opened weekday game is expected too
              OR (fe.kind = 'match' AND tm.notice_days IS NOT NULL
                  AND extract(isodow FROM ge.starts_at AT TIME ZONE tm.tzname) BETWEEN 1 AND 5
                  AND now() >= ge.starts_at - make_interval(days => tm.notice_days::int)))
         AND NOT fh_event_suspended(fe.id, i.person_id)   -- ⛔ mig 1077
         -- 🪑 mig 1607: seeing the game is not owing an answer — an
         -- invitee owes one once called up / reminded for this event (or
         -- once he answers, so his answer counts).  Till then Remind all
         -- and the tiles leave him in Reserves.
         AND (fh_event_asked(fe.id, i.person_id)
              OR EXISTS (SELECT 1 FROM fh_event_rsvps ar WHERE ar.fh_event_id = fe.id AND ar.person_id = i.person_id))
      UNION
      -- 🪑 A Reserve / Inactive on the event's team who was called up or
      -- reminded for it (mig 1607) owes an answer for that one event.
      SELECT DISTINCT tp.person_id, fe.id, fe.kind, fe.opponent,
             fe.fh_notes, ge.starts_at, ge.ends_at, 2 AS role_rank
        FROM team_persons tp
        JOIN squad_statuses ss ON ss.id = tp.squad_status_id AND NOT fh_squad_owes_practice(ss.id, tp.team_id)
        JOIN tm ON tm.id = tp.team_id
        JOIN fh_event_teams fet ON fet.team_id = tp.team_id
        JOIN fh_events fe ON fe.id = fet.fh_event_id
                         AND fe.kind IN ('practice','match','intrasquad')
                         AND ($5 = 'all' OR ($5 = 'games') = (fe.kind IN ('match','intrasquad')))
        JOIN gcal_events ge ON ge.id = fe.gcal_event_id
        CROSS JOIN epoch
       WHERE tp.removed_at IS NULL
         AND ($4::int = 0 OR tp.person_id = $4::int)
         AND ($1 <> 'G' OR EXISTS (SELECT 1 FROM girl g WHERE g.person_id = tp.person_id))
         AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
         AND ge.starts_at >= GREATEST(epoch.t, COALESCE(NULLIF($2,'')::timestamptz, '-infinity'))
         AND ge.starts_at > now() - interval '1 day'
         AND fh_event_asked(fe.id, tp.person_id)
         AND NOT fh_event_suspended(fe.id, tp.person_id)
    ), expected_roles AS (
      -- The role on each event, and whether this person wears more than
      -- one hat across the window (then every line names the hat, in the
      -- reminder too — owner 2026-09-25: "for dual role people … showing
      -- what is missing and the role label for it in text/email").  The
      -- words are message_templates kind 'my_role' (mig 438).
      SELECT e.*,
             CASE e.role_rank WHEN 1 THEN 'coach' WHEN 2 THEN 'player' ELSE 'staff' END AS role,
             -- Window functions, not a correlated EXISTS: the latter re-ran
             -- the whole `expected` set per row and took the board to 30 s+.
             (min(e.role_rank) OVER (PARTITION BY e.person_id)
              <> max(e.role_rank) OVER (PARTITION BY e.person_id)) AS dual_role
        FROM expected e
    ), week_events AS (
      -- Every event of the released week (Monday → release window end)
      -- the player owes an answer to, with their answer if any (owner
      -- 2026-09-22: the card shows the whole week as a table "so i can see
      -- if missing all or some and which ones").  still_open: they can
      -- still answer it; otherwise it already happened.
      -- The line is player-facing: kind label + opponent, never the gcal
      -- title.  A practice that carries notes is an unusual one (Barn
      -- Night counts as a practice — owner 2026-09-18), so its notes ride
      -- along in the reminder message while it can still be answered
      -- (message_notes; the board keeps the short line).  Game notes are
      -- kit lists and stay off the reminder.
      SELECT e.person_id, e.fh_event_id, e.starts_at, e.kind,
             (e.ends_at > now()) AS still_open,
             to_char(e.starts_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM') AS "when",
             CASE e.kind WHEN 'match'      THEN 'Game' || COALESCE(' vs ' || NULLIF(BTRIM(e.opponent), ''), '')
                         WHEN 'intrasquad' THEN 'Intra Squad'
                         ELSE 'Practice' END AS what,
             e.role, e.dual_role,
             CASE WHEN e.dual_role
                  THEN COALESCE((SELECT m.body FROM message_templates m
                                  WHERE m.kind = 'my_role' AND m.tier = e.role AND m.is_active
                                  ORDER BY m.sort_order LIMIT 1), upper(e.role))
                  END AS role_label,
             to_char(e.starts_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM')
               || ' — '
               || CASE e.kind WHEN 'match'      THEN 'Game' || COALESCE(' vs ' || NULLIF(BTRIM(e.opponent), ''), '')
                              WHEN 'intrasquad' THEN 'Intra Squad'
                              ELSE 'Practice' END
               || CASE WHEN e.dual_role
                       THEN ' · ' || COALESCE((SELECT m.body FROM message_templates m
                                                WHERE m.kind = 'my_role' AND m.tier = e.role AND m.is_active
                                                ORDER BY m.sort_order LIMIT 1), upper(e.role))
                       ELSE '' END AS line,
             CASE WHEN e.ends_at > now() AND e.kind NOT IN ('match','intrasquad')
                  THEN NULLIF(BTRIM(e.fh_notes), '') END AS message_notes,
             rv.response, rv.created_via, rv.responded_at
        FROM expected_roles e
        LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = e.fh_event_id AND rv.person_id = e.person_id
       WHERE e.starts_at >= date_trunc('week', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York'
    ), week_unanswered AS (
      -- The week's events with no answer.  The board card lists both open
      -- and missed; the reminder only lists the still-open ones — an event
      -- that already went by would just confuse the player (owner 2026-09-19).
      SELECT * FROM week_events WHERE response IS NULL
    ), open_events AS (
      SELECT * FROM week_unanswered WHERE still_open
    ), missed_events AS (
      SELECT * FROM week_unanswered WHERE NOT still_open
    )
)SQL";

}  // namespace

json RsvpBoard::list(const std::string& sectionCode,
                     const std::string& windowStart,
                     const std::string& kind,
                     const std::vector<long long>& scopeTeamIds) {
    auto* db = Database::getInstance();
    const std::string sql = std::string("WITH ") + kBaseCtes + R"SQL(
    , stats AS (
      SELECT e.person_id,
             count(*)                                                  AS expected,
             count(rv.id)                                              AS answered,
             count(rv.id) FILTER (WHERE rv.created_via = 'standing')   AS standing
        FROM expected e
        LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = e.fh_event_id AND rv.person_id = e.person_id
       GROUP BY e.person_id
    )
    SELECT p.id AS person_id,
           COALESCE(p.first_name,'') AS first_name, COALESCE(p.last_name,'') AS last_name,
           p.parent_person_id,
           COALESCE(par.first_name,'') AS parent_first_name,
           COALESCE(s.expected, 0) AS expected, COALESCE(s.answered, 0) AS answered,
           COALESCE(s.standing, 0) AS standing,
           (SELECT COALESCE(jsonb_agg(jsonb_build_object('id', tm.id, 'label', COALESCE(tm.label, tm.name))
                                      ORDER BY tm.board_sort_order), '[]'::jsonb)
              FROM (SELECT DISTINCT team_id FROM roster WHERE person_id = p.id) r
              JOIN tm ON tm.id = r.team_id)::text AS teams,
           -- The hat this person mostly wears on the board (coach > player > staff)
           -- and whether they wear more than one (owner 2026-09-25).
           (SELECT CASE MIN(e.role_rank) WHEN 1 THEN 'coach' WHEN 2 THEN 'player' WHEN 3 THEN 'staff' END
              FROM expected e WHERE e.person_id = p.id) AS role,
           (SELECT MIN(e.role_rank) <> MAX(e.role_rank) FROM expected e WHERE e.person_id = p.id) AS dual_role,
           fh_dues_eligible(p.id) AS dues_eligible,
           -- Age badge (owner 2026-10-06): the player's single age this
           -- season from their birth date, beside the oldest age their board
           -- teams are named for, so a card shows who plays up or over.
           fh_youth_single_age(p.birth_date, fh_season_end_year(now())) AS single_age,
           (SELECT max(fh_team_age(r.team_id)) FROM roster r WHERE r.person_id = p.id) AS team_age,
           fh_person_injury_label(p.id) AS injury,   -- mig 510; NULL = healthy
           (SELECT COALESCE(jsonb_agg(jsonb_build_object('fh_event_id', o.fh_event_id, 'line', o.line,
                                                         'day', to_char(o.starts_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD'))
                                      ORDER BY o.starts_at), '[]'::jsonb)
              FROM open_events o WHERE o.person_id = p.id)::text AS open_events,
           (SELECT COALESCE(jsonb_agg(jsonb_build_object('fh_event_id', o.fh_event_id, 'line', o.line,
                                                         'day', to_char(o.starts_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD'))
                                      ORDER BY o.starts_at), '[]'::jsonb)
              FROM missed_events o WHERE o.person_id = p.id)::text AS missed_events,
           (SELECT COALESCE(jsonb_agg(jsonb_build_object('fh_event_id', w.fh_event_id, 'when', w."when", 'what', w.what,
                                                         'day', to_char(w.starts_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD'),
                                                         'still_open', w.still_open, 'response', w.response, 'via', w.created_via,
                                                         'role', w.role, 'role_label', w.role_label)
                                      ORDER BY w.starts_at), '[]'::jsonb)
              FROM week_events w WHERE w.person_id = p.id)::text AS week_events,
           to_char(lr.responded_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS last_rsvp_at, lr.created_via AS last_rsvp_via, lr.response AS last_rsvp_response,
           (SELECT to_char(max(rv.responded_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') FROM fh_event_rsvps rv
             WHERE rv.person_id = p.id AND rv.created_via = 'manual') AS last_manual_rsvp_at,
           du.months_overdue, du.la_payment_status, du.variant AS dues_variant,
           pay.amount AS last_payment_amount, to_char(pay.paid_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS last_payment_at,
           to_char(rem.sent_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS last_reminder_at, rem.channel AS last_reminder_channel,
           rem.sender AS last_reminder_by, rem.is_group AS last_reminder_group,
           (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = p.id) AS reminders_total,
           (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = p.id
               AND t.sent_at >= date_trunc('week', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York') AS reminders_week,
           -- Per channel (owner 2026-09-22): "I sent 2 emails and no
           -- response yet, let me try a text".
           (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = p.id AND t.channel = 'sms')   AS reminders_total_sms,
           (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = p.id AND t.channel = 'email') AS reminders_total_email,
           (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = p.id AND t.channel = 'sms'
               AND t.sent_at >= date_trunc('week', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York') AS reminders_week_sms,
           (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = p.id AND t.channel = 'email'
               AND t.sent_at >= date_trunc('week', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York') AS reminders_week_email,
           ph.phone_number AS phone, em.email AS email
      FROM (SELECT DISTINCT person_id FROM roster) m
      JOIN persons p ON p.id = m.person_id
      LEFT JOIN persons par ON par.id = p.parent_person_id
      LEFT JOIN stats s ON s.person_id = p.id
      LEFT JOIN LATERAL (
            SELECT rv.responded_at, rv.created_via, rv.response FROM fh_event_rsvps rv
             WHERE rv.person_id = p.id ORDER BY rv.responded_at DESC LIMIT 1) lr ON true
      LEFT JOIN LATERAL (
            SELECT fh_membership_months_overdue(plm.id) AS months_overdue, plm.la_payment_status, lp.variant   -- mig 690
              FROM person_la_memberships plm
              JOIN leagueapps_programs lp ON lp.program_id = plm.la_program_id
             WHERE plm.person_id = p.id AND plm.ended_at IS NULL
               AND lp.variant IN ('active', 'inactive') AND lp.is_membership   -- mig 4153
             ORDER BY (lp.variant = 'active') DESC, plm.id DESC LIMIT 1) du ON true
      -- Youth dues are paid from the parent's LeagueApps account.
      LEFT JOIN LATERAL (
            SELECT pp.amount, pp.paid_at FROM person_payments pp
             WHERE pp.la_user_id IN (
                     CASE WHEN p.la_user_id   ~ '^[0-9]+$' THEN p.la_user_id::bigint   END,
                     CASE WHEN par.la_user_id ~ '^[0-9]+$' THEN par.la_user_id::bigint END)
               AND pp.txn_type IN ('Charge', 'Offline Payment', 'Bank')
               AND pp.amount > 0
             ORDER BY pp.paid_at DESC LIMIT 1) pay ON true
      LEFT JOIN LATERAL (
            SELECT rr.sent_at, rr.channel, rr.is_group, COALESCE(sp.first_name, '') AS sender
              FROM rsvp_reminders rr
              LEFT JOIN users su   ON su.id = rr.sent_by_user_id
              LEFT JOIN persons sp ON sp.id = su.person_id
             WHERE rr.person_id = p.id ORDER BY rr.sent_at DESC LIMIT 1) rem ON true
      -- Contact: the parent's for youth, falling back to the player's own.
      LEFT JOIN LATERAL (
            SELECT x.phone_number FROM person_phones x
             WHERE x.person_id IN (COALESCE(p.parent_person_id, p.id), p.id)
               AND COALESCE(x.can_receive_sms, true)
             ORDER BY (x.person_id = COALESCE(p.parent_person_id, p.id)) DESC,
                      x.is_primary DESC NULLS LAST, x.id LIMIT 1) ph ON true
      LEFT JOIN LATERAL (
            SELECT x.email FROM person_emails x
             WHERE x.person_id IN (COALESCE(p.parent_person_id, p.id), p.id)
             ORDER BY (x.person_id = COALESCE(p.parent_person_id, p.id)) DESC,
                      x.is_primary DESC NULLS LAST, x.id LIMIT 1) em ON true
     ORDER BY p.last_name, p.first_name
    )SQL";

    auto rows = db->query(sql, {sectionCode, windowStart, pgIntArray(scopeTeamIds), "0", kind});

    auto iso = [](const pqxx::row& row, const char* col) -> json {
        return row[col].is_null() ? json(nullptr) : json(std::string(row[col].c_str()));
    };

    json people = json::array();
    for (const auto& row : rows) {
        const long long expected = row["expected"].as<long long>();
        const long long answered = row["answered"].as<long long>();
        json p = {
            {"person_id",         row["person_id"].as<long long>()},
            {"first_name",        row["first_name"].c_str()},
            {"last_name",         row["last_name"].c_str()},
            {"youth",             !row["parent_person_id"].is_null()},
            {"parent_first_name", row["parent_first_name"].c_str()},
            {"teams",             json::parse(row["teams"].c_str())},
            {"role",              textOrNull(row, "role")},
            {"dual_role",         !row["dual_role"].is_null() && row["dual_role"].as<bool>()},
            {"expected",          expected},
            {"answered",          answered},
            {"standing",          row["standing"].as<long long>()},
            {"rsvp_pct",          expected > 0 ? json(static_cast<int>((answered * 100 + expected / 2) / expected))
                                               : json(nullptr)},
            {"open_events",       json::parse(row["open_events"].c_str())},
            {"missed_events",     json::parse(row["missed_events"].c_str())},
            {"week_events",       json::parse(row["week_events"].c_str())},
            {"last_rsvp_at",        iso(row, "last_rsvp_at")},
            {"last_rsvp_via",       textOrNull(row, "last_rsvp_via")},
            {"last_rsvp_response",  textOrNull(row, "last_rsvp_response")},
            {"last_manual_rsvp_at", iso(row, "last_manual_rsvp_at")},
            {"months_overdue",    row["months_overdue"].is_null() ? json(nullptr) : json(row["months_overdue"].as<int>())},
            {"dues_eligible",     row["dues_eligible"].is_null() ? true : row["dues_eligible"].as<bool>()},   // migration 416
            {"single_age",        row["single_age"].is_null() ? json(nullptr) : json(row["single_age"].as<int>())},
            {"team_age",          row["team_age"].is_null()   ? json(nullptr) : json(row["team_age"].as<int>())},
            {"injury",            textOrNull(row, "injury")},
            {"payment_status",    textOrNull(row, "la_payment_status")},
            {"dues_variant",      textOrNull(row, "dues_variant")},
            {"last_payment_amount", row["last_payment_amount"].is_null() ? json(nullptr)
                                        : json(row["last_payment_amount"].as<double>())},
            {"last_payment_at",   iso(row, "last_payment_at")},
            {"last_reminder", row["last_reminder_at"].is_null() ? json(nullptr) : json{
                {"sent_at", row["last_reminder_at"].c_str()},
                {"channel", row["last_reminder_channel"].c_str()},
                {"by",      row["last_reminder_by"].c_str()},
                {"group",   row["last_reminder_group"].as<bool>()}}},
            {"reminders_total",   row["reminders_total"].as<int>()},
            {"reminders_week",    row["reminders_week"].as<int>()},
            {"reminders_total_sms",   row["reminders_total_sms"].as<int>()},
            {"reminders_total_email", row["reminders_total_email"].as<int>()},
            {"reminders_week_sms",    row["reminders_week_sms"].as<int>()},
            {"reminders_week_email",  row["reminders_week_email"].as<int>()},
            {"has_phone",         !row["phone"].is_null()},
            {"has_email",         !row["email"].is_null()},
        };
        people.push_back(std::move(p));
    }
    return people;
}

json RsvpBoard::teamGroups() {
    json out = json::array();
    auto rows = Database::getInstance()->query(R"SQL(
        SELECT g.id, g.label,
               COALESCE((SELECT json_agg(gt.team_id ORDER BY gt.team_id)::text
                           FROM rsvp_team_group_teams gt WHERE gt.group_id = g.id), '[]') AS team_ids
          FROM rsvp_team_groups g
         WHERE g.is_active
         ORDER BY g.sort_order, g.id
    )SQL");
    for (const auto& r : rows) {
        out.push_back({
            {"id",       r["id"].as<long long>()},
            {"label",    r["label"].c_str()},
            {"team_ids", json::parse(r["team_ids"].c_str())},
        });
    }
    return out;
}

json RsvpBoard::weekEvents(const std::string& sectionCode,
                           const std::vector<long long>& scopeTeamIds) {
    auto* db = Database::getInstance();
    // $2 (window start) is '' here: an upcoming event is inside every window.
    // Every still-answerable event of the released week, per team, plus
    // each team's next game when it lies beyond the release window (shown
    // as "not released yet").  The board filters these tiles by its day
    // and event pills (owner 2026-09-22: a snapshot of games AND practices;
    // "if we have today selected and no games should we even show games?").
    const std::string sql = std::string("WITH ") + kBaseCtes + R"SQL(
    -- Lead with the handful of future calendar rows (gcal_events_starts_at_idx)
    -- rather than every fh_events row: after roster grew a row per role
    -- (2026-09-25) the planner flipped to scanning all 10k events and
    -- re-hashing tm per row — 31 s for one section, 0.2 s this way.
    , fut AS MATERIALIZED (
      SELECT ge.id AS gcal_event_id, ge.starts_at, ge.ends_at
        FROM gcal_events ge
       WHERE ge.starts_at > now() - interval '1 day'
         AND ge.ends_at > now()
         AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
    ), ng AS MATERIALIZED (
      SELECT DISTINCT ON (tm.id) tm.id AS team_id, fe.id AS fh_event_id
        FROM fut
        JOIN fh_events fe ON fe.gcal_event_id = fut.gcal_event_id AND fe.kind = 'match'
        JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
        JOIN tm ON tm.id = fet.team_id
       ORDER BY tm.id, fut.starts_at
    ), ev AS MATERIALIZED (
      SELECT tm.id AS team_id, COALESCE(tm.label, tm.name) AS team_label, tm.board_sort_order,
             fe.id AS fh_event_id, fe.kind, fe.opponent, fe.is_home, fut.starts_at,
             -- mig 627: an early-opened weekday game is released too
             (fut.starts_at < tm.window_end
              OR (fe.kind = 'match' AND tm.notice_days IS NOT NULL
                  AND extract(isodow FROM fut.starts_at AT TIME ZONE tm.tzname) BETWEEN 1 AND 5
                  AND now() >= fut.starts_at - make_interval(days => tm.notice_days::int))) AS released
        FROM fut
        JOIN fh_events fe ON fe.gcal_event_id = fut.gcal_event_id AND fe.kind IN ('practice','match','intrasquad')
        JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
        JOIN tm ON tm.id = fet.team_id
       WHERE (fut.starts_at < tm.window_end
              OR (fe.kind = 'match' AND tm.notice_days IS NOT NULL
                  AND extract(isodow FROM fut.starts_at AT TIME ZONE tm.tzname) BETWEEN 1 AND 5
                  AND now() >= fut.starts_at - make_interval(days => tm.notice_days::int))
              OR EXISTS (SELECT 1 FROM ng WHERE ng.team_id = tm.id AND ng.fh_event_id = fe.id))
    )
    SELECT ev.team_id, ev.team_label, ev.fh_event_id, ev.kind, ev.is_home, ev.released,
           COALESCE(NULLIF(BTRIM(ev.opponent), ''), 'TBD') AS opponent,
           to_char(ev.starts_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS starts_at,
           to_char(ev.starts_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM') AS when_text,
           to_char(ev.starts_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD') AS day,
           c.expected, c.yes, c.yes_ineligible, c.no,
           c.coaches, c.coaches_yes, c.coaches_no, c.staff, c.staff_yes, c.staff_no,
           t.expected AS all_expected, t.yes AS all_yes, t.yes_ineligible AS all_yes_ineligible, t.no AS all_no,
           t.coaches AS all_coaches, t.coaches_yes AS all_coaches_yes, t.coaches_no AS all_coaches_no,
           t.staff AS all_staff, t.staff_yes AS all_staff_yes, t.staff_no AS all_staff_no
      FROM ev
      -- A yes from someone over the dues line (migration 416) is kept but
      -- counted apart (owner 2026-09-23): `yes` is eligible yeses only,
      -- `yes_ineligible` the rest; unanswered = expected − both − no.
      -- Players only in expected / yes / no (owner 2026-10-06: coaches
      -- "NEVER add them to the player total or any other total"); the
      -- coaches (role_rank 1) and staff (3) on the event are counted apart.
      CROSS JOIN LATERAL (
            SELECT count(*) FILTER (WHERE e.role_rank = 2) AS expected,
                   count(*) FILTER (WHERE e.role_rank = 2 AND rv.response = 'yes' AND     fh_dues_eligible(e.person_id)) AS yes,
                   count(*) FILTER (WHERE e.role_rank = 2 AND rv.response = 'yes' AND NOT fh_dues_eligible(e.person_id)) AS yes_ineligible,
                   count(*) FILTER (WHERE e.role_rank = 2 AND rv.response = 'no')  AS no,
                   count(*) FILTER (WHERE e.role_rank = 1) AS coaches,
                   count(*) FILTER (WHERE e.role_rank = 1 AND rv.response = 'yes') AS coaches_yes,
                   count(*) FILTER (WHERE e.role_rank = 1 AND rv.response = 'no')  AS coaches_no,
                   count(*) FILTER (WHERE e.role_rank = 3) AS staff,
                   count(*) FILTER (WHERE e.role_rank = 3 AND rv.response = 'yes') AS staff_yes,
                   count(*) FILTER (WHERE e.role_rank = 3 AND rv.response = 'no')  AS staff_no
              -- One row per (person, team): roster carries a row per role now.
              FROM (SELECT DISTINCT person_id, team_id FROM roster) r
              JOIN expected e ON e.person_id = r.person_id AND e.fh_event_id = ev.fh_event_id
              LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = e.fh_event_id AND rv.person_id = e.person_id
             WHERE r.team_id = ev.team_id) c
      -- Across every team on the event, each person once (owner
      -- 2026-09-22: APSL players are also on Liga 1, so per-team tiles
      -- double-count a shared practice; `expected` is already one row per
      -- person per event).
      CROSS JOIN LATERAL (
            SELECT count(*) FILTER (WHERE e.role_rank = 2) AS expected,
                   count(*) FILTER (WHERE e.role_rank = 2 AND rv.response = 'yes' AND     fh_dues_eligible(e.person_id)) AS yes,
                   count(*) FILTER (WHERE e.role_rank = 2 AND rv.response = 'yes' AND NOT fh_dues_eligible(e.person_id)) AS yes_ineligible,
                   count(*) FILTER (WHERE e.role_rank = 2 AND rv.response = 'no')  AS no,
                   count(*) FILTER (WHERE e.role_rank = 1) AS coaches,
                   count(*) FILTER (WHERE e.role_rank = 1 AND rv.response = 'yes') AS coaches_yes,
                   count(*) FILTER (WHERE e.role_rank = 1 AND rv.response = 'no')  AS coaches_no,
                   count(*) FILTER (WHERE e.role_rank = 3) AS staff,
                   count(*) FILTER (WHERE e.role_rank = 3 AND rv.response = 'yes') AS staff_yes,
                   count(*) FILTER (WHERE e.role_rank = 3 AND rv.response = 'no')  AS staff_no
              FROM expected e
              LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = e.fh_event_id AND rv.person_id = e.person_id
             WHERE e.fh_event_id = ev.fh_event_id) t
     WHERE EXISTS (SELECT 1 FROM roster r WHERE r.team_id = ev.team_id)
     ORDER BY ev.starts_at, ev.board_sort_order
    )SQL";
    auto rows = db->query(sql, {sectionCode, "", pgIntArray(scopeTeamIds), "0", "all"});

    json events = json::array();
    for (const auto& row : rows) {
        const long long expected = row["expected"].as<long long>();
        const long long yes = row["yes"].as<long long>();
        const long long yesIneligible = row["yes_ineligible"].as<long long>();
        const long long no  = row["no"].as<long long>();
        const long long allExpected = row["all_expected"].as<long long>();
        const long long allYes      = row["all_yes"].as<long long>();
        const long long allYesIneligible = row["all_yes_ineligible"].as<long long>();
        const long long allNo       = row["all_no"].as<long long>();
        events.push_back({
            {"team_id",     row["team_id"].as<long long>()},
            {"team_label",  row["team_label"].c_str()},
            {"fh_event_id", row["fh_event_id"].as<long long>()},
            {"kind",        row["kind"].c_str()},
            {"opponent",    row["opponent"].c_str()},
            {"is_home",     row["is_home"].is_null() ? json(nullptr) : json(row["is_home"].as<bool>())},
            {"starts_at",   row["starts_at"].c_str()},
            {"when_text",   row["when_text"].c_str()},
            {"day",         row["day"].c_str()},
            {"released",    row["released"].as<bool>()},
            {"expected",    expected},
            {"yes",         yes},
            {"yes_ineligible", yesIneligible},
            {"no",          no},
            {"unanswered",  expected - yes - yesIneligible - no},
            {"all_expected",   allExpected},
            {"all_yes",        allYes},
            {"all_yes_ineligible", allYesIneligible},
            {"all_no",         allNo},
            {"all_unanswered", allExpected - allYes - allYesIneligible - allNo},
        });
        // Coaches and staff apart from the players (owner 2026-10-06).
        auto& ev = events.back();
        for (const char* pre : {"", "all_"}) {
            for (const char* who : {"coaches", "staff"}) {
                const std::string k = std::string(pre) + who;
                const long long n   = row[k.c_str()].as<long long>();
                const long long y   = row[(k + "_yes").c_str()].as<long long>();
                const long long no_ = row[(k + "_no").c_str()].as<long long>();
                ev[k] = n; ev[k + "_yes"] = y; ev[k + "_no"] = no_; ev[k + "_unanswered"] = n - y - no_;
            }
        }
    }
    return events;
}

std::vector<RsvpBoard::Recipient> RsvpBoard::messageRecipients(long long personId) {
    std::vector<Recipient> out;
    for (const auto& r : Database::getInstance()->query(
            "SELECT m.recipient_person_id, COALESCE(p.first_name, '') AS fn "
            "  FROM fh_message_recipients($1::int) m JOIN persons p ON p.id = m.recipient_person_id "
            " ORDER BY m.ord", {std::to_string(personId)}))
        out.push_back({r["recipient_person_id"].as<long long>(), r["fn"].c_str()});
    return out;
}

RsvpBoard::ReminderContext RsvpBoard::reminderContext(long long personId, long long recipientPersonId) {
    auto* db = Database::getInstance();
    ReminderContext ctx;

    // The recipient: the one asked for, if they really are one of this
    // person's recipients (mig 682), else the first (primary parent / self).
    auto who = db->query(R"SQL(
        SELECT COALESCE(p.first_name,'') AS fn, m.recipient_person_id AS rid,
               COALESCE(rp.first_name,'') AS recipient_fn,
               fh_recipient_phone(m.recipient_person_id, p.id) AS phone,
               fh_recipient_email(m.recipient_person_id, p.id) AS email
          FROM persons p
          JOIN LATERAL (SELECT x.recipient_person_id FROM fh_message_recipients(p.id) x
                         ORDER BY (x.recipient_person_id = $2::int) DESC, x.ord LIMIT 1) m ON true
          JOIN persons rp ON rp.id = m.recipient_person_id
         WHERE p.id = $1::int)SQL", {std::to_string(personId), std::to_string(recipientPersonId)});
    if (who.empty()) return ctx;
    ctx.found              = true;
    ctx.playerFirstName    = who[0]["fn"].c_str();
    ctx.recipientPersonId  = who[0]["rid"].as<long long>();
    ctx.youth              = ctx.recipientPersonId != personId;
    ctx.recipientFirstName = who[0]["recipient_fn"].c_str();
    if (!who[0]["phone"].is_null()) ctx.phone = who[0]["phone"].c_str();
    if (!who[0]["email"].is_null()) ctx.email = who[0]["email"].c_str();

    const std::string sql = std::string("WITH ") + kBaseCtes + R"SQL(
        SELECT 'team' AS what, r.team_id::bigint AS id, NULL::text AS line, NULL::timestamptz AS starts_at,
               NULL::text AS day, false AS travel_game, NULL::text AS kind, NULL::text AS deadline,
               NULL::text AS callup
          FROM roster r
        UNION ALL
        SELECT 'event', o.fh_event_id,
               -- A game's line carries its RSVP deadline (mig 507) — for the
               -- player hat only; coaches and staff do not start.  Nor does
               -- a call-up (mig 1069): the starter rule is the squad's.
               o.line || COALESCE(E'\n  ' || CASE WHEN o.role = 'player' AND NOT o.invited THEN fh_rsvp_deadline_note(o.fh_event_id) END, '')
                      || COALESCE(E'\n  ' || o.message_notes, ''), o.starts_at,
               to_char(o.starts_at AT TIME ZONE 'America/New_York', 'YYYY-MM-DD'),
               -- A travel team's game earns the reminder its travel line
               -- (mig 509) — the player hat only, like the deadline.
               (o.role = 'player' AND NOT o.invited AND fh_is_travel_game(o.fh_event_id)),
               -- The kind and the deadline on their own (mig 538): the
               -- reminder now says how many game / practice RSVPs are
               -- missing instead of listing them.
               o.kind,
               CASE WHEN o.role = 'player' AND NOT o.invited THEN fh_rsvp_deadline_note(o.fh_event_id) END,
               -- 🎟 Call-up / call-down / call-in (mig 1069): the reminder
               -- for this game speaks to someone asked in from another squad.
               CASE WHEN o.invited THEN fh_event_invite_badge(o.fh_event_id, o.person_id::int)::text END
          FROM (SELECT oe.*, fh_event_invited(oe.fh_event_id, oe.person_id::int) AS invited FROM open_events oe) o
         ORDER BY what, starts_at)SQL";
    auto collect = [&](long long pid, const std::string& firstName, bool teamsToo) {
        auto rows = db->query(sql, {"", "", "{}", std::to_string(pid), "all"});
        for (const auto& row : rows) {
            if (std::string(row["what"].c_str()) == "team") {
                if (teamsToo) ctx.teamIds.push_back(row["id"].as<long long>());
            } else {
                OpenEvent ev{row["id"].as<long long>(), row["line"].c_str(),
                             row["day"].is_null() ? std::string{} : row["day"].c_str(),
                             row["kind"].is_null() ? std::string{} : row["kind"].c_str(),
                             row["deadline"].is_null() ? std::string{} : row["deadline"].c_str(),
                             pid, firstName,
                             row["callup"].is_null() ? std::string{} : row["callup"].c_str()};
                ctx.openEvents.push_back(std::move(ev));
                if (row["travel_game"].as<bool>()) ctx.travelGame = true;
            }
        }
    };
    collect(personId, ctx.playerFirstName, true);

    // ONE reminder per human (mig 542) — owner 2026-10-07: "i don't want
    // to send them 2x" / "same with coaches who also play on team".  The
    // recipient's own open events (every hat: player, coach, staff — the
    // roster CTE already folds a coach-player into one person) and every
    // child of theirs on a board team ride along with the clicked one.
    if (ctx.youth) collect(ctx.recipientPersonId, ctx.recipientFirstName, false);
    auto kids = db->query(R"SQL(
        SELECT DISTINCT p.id, COALESCE(p.first_name, '') AS fn
          FROM persons p
          JOIN team_persons tp ON tp.person_id = p.id AND tp.removed_at IS NULL
          JOIN teams t ON t.id = tp.team_id AND t.is_active AND (t.board_sort_order IS NOT NULL OR t.rsvp_board)
         WHERE fh_is_guardian($1::int, p.id) AND p.id <> $2::int
         ORDER BY fn, p.id)SQL", {std::to_string(ctx.recipientPersonId), std::to_string(personId)});
    for (const auto& r : kids) {
        const long long sid = r["id"].as<long long>();
        ctx.siblings.emplace_back(sid, r["fn"].c_str());
        collect(sid, r["fn"].c_str(), false);
    }
    return ctx;
}

RsvpBoard::GroupReminderContext RsvpBoard::groupReminderContext(
        const std::string& sectionCode, long long fhEventId, const std::vector<long long>& teamIds,
        const std::string& role) {
    auto* db = Database::getInstance();
    GroupReminderContext ctx;
    const std::string sql = std::string("WITH ") + kBaseCtes + R"SQL(
        SELECT p.id AS person_id, mr.recipient_person_id,
               o.line || COALESCE(E'\n  ' || CASE WHEN o.role = 'player' THEN fh_rsvp_deadline_note(o.fh_event_id) END, '')
                      || COALESCE(E'\n  ' || o.message_notes, '') AS line,
               ph.phone_number AS phone, em.email AS email,
               fh_is_travel_game($6::bigint) AS travel_game,   -- mig 509
               (SELECT jsonb_agg(jsonb_build_object(
                         'id', w.fh_event_id,
                         'line', w.line || COALESCE(E'\n  ' || CASE WHEN w.role = 'player' THEN fh_rsvp_deadline_note(w.fh_event_id) END, ''),
                         'at', to_char(w.starts_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS'))
                       ORDER BY w.starts_at)
                  FROM open_events w WHERE w.person_id = p.id)::text AS week_events
          FROM open_events o
          JOIN persons p ON p.id = o.person_id
          -- One row per recipient: each parent, or the player (mig 682).
          CROSS JOIN LATERAL fh_message_recipients(p.id) mr
          CROSS JOIN LATERAL (SELECT fh_recipient_phone(mr.recipient_person_id, p.id) AS phone_number) ph
          CROSS JOIN LATERAL (SELECT fh_recipient_email(mr.recipient_person_id, p.id) AS email) em
         WHERE o.fh_event_id = $6::bigint
           AND ($7::text = 'all' OR o.role = $7::text)   -- #rsvps Who pill (mig 530)
           -- 👋 Not chasing (mig 1520): Remind all skips a man who never
           -- answered anything, and anyone inside the weekly hold.
           AND NOT (o.role = 'player' AND fh_person_needs_onboard(p.id))
           AND fh_rsvp_reminder_held_until(p.id) IS NULL
         ORDER BY p.last_name, p.first_name)SQL";
    auto rows = db->query(sql, {sectionCode, "", pgIntArray(teamIds), "0", "all", std::to_string(fhEventId), role});
    std::vector<std::pair<std::string, OpenEvent>> week;   // (start, event), deduped
    for (const auto& row : rows) {
        if (ctx.line.empty()) ctx.line = row["line"].c_str();
        ctx.travelGame = row["travel_game"].as<bool>();
        GroupRecipient r;
        r.personId          = row["person_id"].as<long long>();
        r.recipientPersonId = row["recipient_person_id"].as<long long>();
        if (!row["phone"].is_null()) r.phone = row["phone"].c_str();
        if (!row["email"].is_null()) r.email = row["email"].c_str();
        for (const auto& ev : json::parse(row["week_events"].c_str())) {
            r.weekEvents.push_back({ev["id"].get<long long>(), ev["line"].get<std::string>()});
            const std::string at = ev["at"].get<std::string>();
            const bool seen = std::any_of(week.begin(), week.end(), [&](const auto& w) {
                return w.second.fhEventId == r.weekEvents.back().fhEventId; });
            if (!seen) week.emplace_back(at, r.weekEvents.back());
        }
        ctx.recipients.push_back(std::move(r));
    }
    std::sort(week.begin(), week.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& w : week) ctx.weekEvents.push_back(std::move(w.second));
    return ctx;
}

RsvpBoard::RollCall RsvpBoard::rollCall(const std::string& sectionCode, long long fhEventId,
                                        const std::vector<long long>& teamIds, const std::string& nameStyle) {
    auto* db = Database::getInstance();
    RollCall rc;
    const std::string sql = std::string("WITH ") + kBaseCtes + R"SQL(
        SELECT COALESCE(p.first_name, '') || CASE WHEN $7 = 'full' AND COALESCE(p.last_name, '') <> '' THEN ' ' || left(p.last_name, 1) || '.' ELSE '' END AS name,
               rv.response,
               to_char(e.starts_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM') || ' — '
                 || CASE e.kind WHEN 'match' THEN 'Game' || COALESCE(' vs ' || NULLIF(BTRIM(e.opponent), ''), '')
                                WHEN 'intrasquad' THEN 'Intra Squad' ELSE 'Practice' END AS line,
               fh_rsvp_deadline_note(e.fh_event_id) AS deadline,
               fh_recipient_phone(mr.recipient_person_id, p.id) AS phone, p.id AS person_id, mr.ord,
               fh_person_needs_onboard(p.id) AS onboard   -- 👋 mig 1520: never named as a straggler
          FROM expected e
          JOIN persons p ON p.id = e.person_id
          CROSS JOIN LATERAL fh_message_recipients(p.id) mr   -- every parent (mig 682)
          LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = e.fh_event_id AND rv.person_id = e.person_id
         WHERE e.fh_event_id = $6::bigint AND e.role_rank = 2
         ORDER BY p.last_name, p.first_name)SQL";
    // The base CTEs work out every expected answer since the first RSVP
    // ever ($2 empty) and only then keep this event — ~15 s a card, per
    // game.  Starting the window at this event's own kickoff keeps the
    // same rows for it (the WHERE below picks it) at a fraction of the work.
    std::string from;
    {
        auto st = db->query("SELECT to_char(ge.starts_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"') AS s"
                            "  FROM fh_events fe JOIN gcal_events ge ON ge.id = fe.gcal_event_id WHERE fe.id = $1::bigint",
                            {std::to_string(fhEventId)});
        if (!st.empty() && !st[0]["s"].is_null()) from = st[0]["s"].c_str();
    }
    auto rows = db->query(sql, {sectionCode, from, pgIntArray(teamIds), "0", "all", std::to_string(fhEventId), nameStyle});
    std::set<std::string> phones;
    for (const auto& r : rows) {
        rc.found = true;
        if (rc.line.empty()) rc.line = r["line"].c_str();
        if (rc.deadline.empty() && !r["deadline"].is_null()) rc.deadline = r["deadline"].c_str();
        const std::string name = r["name"].c_str();
        // A kid with two parents is one row per parent (mig 682): the name
        // goes on the card once, every parent's phone into the text.
        if (r["ord"].as<int>() == 1) {
            if (r["response"].is_null()) { if (!r["onboard"].as<bool>()) rc.noResponse.push_back(name); }
            else if (std::string(r["response"].c_str()) == "yes") rc.going.push_back(name);
            else rc.notGoing.push_back(name);
        }
        if (!r["phone"].is_null()) {
            if (phones.insert(r["phone"].c_str()).second) rc.phones.push_back(r["phone"].c_str());
            rc.phoneKids[r["phone"].c_str()].push_back(r["person_id"].as<long long>());
        }
    }
    return rc;
}

std::string RsvpBoard::rollCallLink(const std::string& sectionCode, std::vector<long long> teamIds, long long byUserId) {
    auto* db = Database::getInstance();
    if (sectionCode.empty()) return "";
    // An admin's scope is "every team" (empty): the link is for the whole
    // section's board teams then.
    if (teamIds.empty()) {
        auto all = db->query("SELECT t.id FROM teams t JOIN club_sections cs ON cs.id = t.club_section_id "
                             " WHERE cs.code = $1 AND t.is_active AND (t.board_sort_order IS NOT NULL OR t.rsvp_board)", {sectionCode});
        for (const auto& r : all) teamIds.push_back(r["id"].as<long long>());
    }
    std::sort(teamIds.begin(), teamIds.end());
    teamIds.erase(std::unique(teamIds.begin(), teamIds.end()), teamIds.end());
    if (teamIds.empty()) return "";
    auto r = db->query("SELECT slug FROM rsvp_roll_call_links WHERE section_code = $1 AND team_ids = $2::bigint[]",
                       {sectionCode, pgIntArray(teamIds)});
    std::string slug;
    if (!r.empty()) slug = r[0]["slug"].c_str();
    else {
        slug = fh::crypto::randomTokenB64Url(9);
        db->query("INSERT INTO rsvp_roll_call_links (slug, section_code, team_ids, created_by_user_id) "
                  "VALUES ($1, $2, $3::bigint[], NULLIF($4::int, 0)) ON CONFLICT (section_code, team_ids) DO NOTHING",
                  {slug, sectionCode, pgIntArray(teamIds), std::to_string(byUserId)});
        auto again = db->query("SELECT slug FROM rsvp_roll_call_links WHERE section_code = $1 AND team_ids = $2::bigint[]",
                               {sectionCode, pgIntArray(teamIds)});
        if (!again.empty()) slug = again[0]["slug"].c_str();
    }
    return MagicLinkService::publicBaseUrl() + "/rc/" + slug;
}

std::vector<long long> RsvpBoard::boardTeamsOf(const std::vector<long long>& personIds, std::string* sectionCode) {
    std::vector<long long> out;
    if (personIds.empty()) return out;
    auto rows = Database::getInstance()->query(R"SQL(
        SELECT DISTINCT tp.team_id, cs.code, t.board_sort_order
          FROM team_persons tp
          JOIN teams t ON t.id = tp.team_id AND t.is_active AND (t.board_sort_order IS NOT NULL OR t.rsvp_board)
          LEFT JOIN club_sections cs ON cs.id = t.club_section_id
         WHERE tp.person_id = ANY($1::bigint[]) AND tp.removed_at IS NULL
         ORDER BY t.board_sort_order)SQL", {pgIntArray(personIds)});
    for (const auto& r : rows) {
        out.push_back(r["team_id"].as<long long>());
        if (sectionCode && sectionCode->empty() && !r["code"].is_null()) *sectionCode = r["code"].c_str();
    }
    return out;
}

json RsvpBoard::rollCallCard(const std::string& slug, bool countOpen, long long fhEventId, bool more) {
    auto* db = Database::getInstance();
    auto link = db->query(R"SQL(
        SELECT l.id, l.section_code, l.team_ids::text AS team_ids,
               cs.roll_call_no_response_names AS names_for_none, cs.roll_call_name_style AS name_style,
               cs.roll_call_layout AS layout,
               (SELECT string_agg(COALESCE(t.label, t.name), ' · ' ORDER BY t.board_sort_order)
                  FROM teams t WHERE t.id = ANY(l.team_ids)) AS teams
          FROM rsvp_roll_call_links l JOIN club_sections cs ON cs.code = l.section_code
         WHERE l.slug = $1)SQL", {slug});
    if (link.empty()) return nullptr;
    const auto& L = link[0];
    if (countOpen) db->query("UPDATE rsvp_roll_call_links SET opens = opens + 1, last_opened_at = now() WHERE id = $1::bigint",
                             {L["id"].c_str()});
    const std::string section = L["section_code"].c_str();
    const std::string nameStyle = L["name_style"].c_str();
    const bool namesForNone = L["names_for_none"].as<bool>();
    std::vector<long long> teamIds;
    {
        std::string lit = L["team_ids"].c_str();
        for (char& c : lit) if (c == '{' || c == '}' || c == ',') c = ' ';
        std::istringstream in(lit); long long v;
        while (in >> v) teamIds.push_back(v);
    }
    // The released, still-open games of these teams.
    // The released, still-open games of these teams — with the team(s)
    // of the link each one belongs to, so the teams layout (mig 546) can
    // group them (U6 In-House, U8 In-House, U8 Travel …).
    auto games = db->query(R"SQL(
        SELECT fe.id, min(ge.starts_at) AS starts_at,
               string_agg(DISTINCT BTRIM(regexp_replace(COALESCE(t.label, t.name), '^[^[:alnum:]]+', '')), ' · ') AS team_labels,
               min(t.board_sort_order) AS team_sort
          FROM fh_events fe
          JOIN gcal_events ge ON ge.id = fe.gcal_event_id
          JOIN fh_event_teams fet ON fet.fh_event_id = fe.id
          JOIN teams t ON t.id = fet.team_id
         WHERE fet.team_id = ANY($1::bigint[])
           AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
           AND CASE WHEN $2::bigint > 0 AND NOT $3::boolean
                    -- One event's card (?e=): any kind, until it ends.
                    THEN fe.id = $2::bigint AND ge.ends_at > now()
                    -- ?e=&more=1: that one, then every open released event
                    -- of the teams, any kind (a reminder covers the week).
                    WHEN $3::boolean
                    THEN ge.ends_at > now() AND (fe.id = $2::bigint
                         OR ge.starts_at < fh_event_window_end(t.club_id, t.club_section_id, ge.starts_at, fe.kind))
                    ELSE fe.kind IN ('match', 'intrasquad') AND ge.ends_at > now()
                     AND ge.starts_at < fh_event_window_end(t.club_id, t.club_section_id, ge.starts_at, fe.kind) END
         GROUP BY fe.id ORDER BY bool_or(fe.id = $2::bigint) DESC, min(t.board_sort_order), min(ge.starts_at))SQL",
        {pgIntArray(teamIds), std::to_string(fhEventId > 0 ? fhEventId : 0), more && fhEventId > 0 ? "true" : "false"});
    // Every team on the link, so the teams layout can show one with no game.
    auto teamRows = db->query(
        "SELECT BTRIM(regexp_replace(COALESCE(t.label, t.name), '^[^[:alnum:]]+', '')) AS label "
        "  FROM teams t WHERE t.id = ANY($1::bigint[]) ORDER BY t.board_sort_order", {pgIntArray(teamIds)});
    json teamList = json::array();
    for (const auto& r : teamRows) teamList.push_back(r["label"].c_str());
    json out = {{"slug", slug}, {"section", section}, {"teams", L["teams"].is_null() ? "" : L["teams"].c_str()},
                {"team_list", teamList}, {"layout", L["layout"].c_str()},
                {"names_for_none", namesForNone}, {"name_style", nameStyle}, {"games", json::array()}};
    if (fhEventId > 0) out["fh_event_id"] = fhEventId;
    if (fhEventId > 0 && more) out["focus_id"] = fhEventId;
    for (const auto& g : games) {
        const long long eventId = g["id"].as<long long>();
        const auto rc = rollCall(section, eventId, teamIds, nameStyle);
        if (!rc.found) continue;
        json game = {{"fh_event_id", eventId}, {"line", rc.line}, {"deadline", rc.deadline},
                     {"team_labels", g["team_labels"].is_null() ? "" : g["team_labels"].c_str()},
                     {"going", rc.going}, {"not_going", rc.notGoing},
                     {"no_response_count", rc.noResponse.size()},
                     {"no_response", namesForNone ? json(rc.noResponse) : json(nullptr)}};
        out["games"].push_back(std::move(game));
    }
    return out;
}

json RsvpBoard::logReminder(long long personId, long long recipientPersonId,
                            const std::string& channel, const std::string& contact,
                            long long sentByUserId,
                            const std::vector<OpenEvent>& events,
                            bool isGroup) {
    auto* db = Database::getInstance();
    auto ins = db->query(
        "INSERT INTO rsvp_reminders (person_id, recipient_person_id, channel, contact, sent_by_user_id, is_group) "
        "VALUES ($1::int, $2::int, $3, $4, NULLIF($5::int, 0), $6::boolean) "
        "RETURNING id, to_char(sent_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS sent_at",
        {std::to_string(personId), std::to_string(recipientPersonId), channel, contact,
         std::to_string(sentByUserId), isGroup ? "true" : "false"});
    const std::string reminderId = ins[0]["id"].c_str();
    for (const auto& ev : events) {
        db->query("INSERT INTO rsvp_reminder_events (rsvp_reminder_id, fh_event_id) "
                  "VALUES ($1::bigint, $2::bigint) ON CONFLICT DO NOTHING",
                  {reminderId, std::to_string(ev.fhEventId)});
    }
    std::string by;
    if (sentByUserId > 0) {
        auto s = db->query("SELECT COALESCE(p.first_name,'') AS fn FROM users u "
                           "JOIN persons p ON p.id = u.person_id WHERE u.id = $1::int",
                           {std::to_string(sentByUserId)});
        if (!s.empty()) by = s[0]["fn"].c_str();
    }
    auto tally = db->query(
        "WITH wk AS (SELECT date_trunc('week', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York' AS start) "
        "SELECT count(*) AS total, count(*) FILTER (WHERE sent_at >= wk.start) AS week, "
        "       count(*) FILTER (WHERE channel = 'sms')   AS total_sms, "
        "       count(*) FILTER (WHERE channel = 'email') AS total_email, "
        "       count(*) FILTER (WHERE channel = 'sms'   AND sent_at >= wk.start) AS week_sms, "
        "       count(*) FILTER (WHERE channel = 'email' AND sent_at >= wk.start) AS week_email "
        "  FROM rsvp_reminders, wk WHERE person_id = $1::int GROUP BY wk.start",
        {std::to_string(personId)});
    const auto& t = tally[0];
    return {{"sent_at", ins[0]["sent_at"].c_str()}, {"channel", channel}, {"by", by}, {"group", isGroup},
            {"total", t["total"].as<int>()}, {"week", t["week"].as<int>()},
            {"total_sms", t["total_sms"].as<int>()}, {"total_email", t["total_email"].as<int>()},
            {"week_sms", t["week_sms"].as<int>()},   {"week_email", t["week_email"].as<int>()}};
}

json RsvpBoard::remindersForEvent(long long fhEventId) {
    // A reminder lists the player's whole week, so it answers for every
    // game of that week, not only the ones it named (owner 2026-09-21:
    // "if we send remind for a person for apsl game it should grey out the
    // button for liga 1 too").  count = sends that week on the channel;
    // total = every reminder the player has ever needed.
    auto rows = Database::getInstance()->query(R"SQL(
        WITH wk AS (
          SELECT date_trunc('week', ge.starts_at AT TIME ZONE 'America/New_York') AS week_start
            FROM fh_events fe JOIN gcal_events ge ON ge.id = fe.gcal_event_id
           WHERE fe.id = $1::bigint
        )
        SELECT rr.person_id, rr.channel, count(*) AS n,
               to_char(max(rr.sent_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS sent_at,
               (SELECT count(*) FROM rsvp_reminders t WHERE t.person_id = rr.person_id) AS total
          FROM rsvp_reminders rr, wk
         WHERE EXISTS (SELECT 1 FROM rsvp_reminder_events re
                         JOIN fh_events fe2   ON fe2.id = re.fh_event_id
                         JOIN gcal_events ge2 ON ge2.id = fe2.gcal_event_id
                        WHERE re.rsvp_reminder_id = rr.id
                          AND date_trunc('week', ge2.starts_at AT TIME ZONE 'America/New_York') = wk.week_start)
         GROUP BY rr.person_id, rr.channel)SQL",
        {std::to_string(fhEventId)});
    json out = json::object();
    for (const auto& row : rows) {
        out[row["person_id"].c_str()][row["channel"].c_str()] =
            {{"sent_at", row["sent_at"].c_str()}, {"count", row["n"].as<int>()}};
        out[row["person_id"].c_str()]["total"] = row["total"].as<int>();
    }
    // relay: the newest RSVP reminder that went from the owner's phone
    // (FH Texter, purpose remind:…) that week — what the phone reported
    // back (queued / sent / delivered / failed + why) and when the link in
    // it was first really opened (magic_link_opens, previews skipped).
    // Owner 2026-10-26: "can it send back success?"
    auto relay = Database::getInstance()->query(R"SQL(
        WITH wk AS (
          SELECT date_trunc('week', ge.starts_at AT TIME ZONE 'America/New_York') AS week_start
            FROM fh_events fe JOIN gcal_events ge ON ge.id = fe.gcal_event_id
           WHERE fe.id = $1::bigint
        )
        SELECT DISTINCT ON (t.for_person_id) t.for_person_id, t.status, t.error,
               to_char(COALESCE(t.delivered_at, t.sent_at, t.created_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS at,
               to_char((SELECT min(o.opened_at) FROM magic_link_opens o
                         WHERE o.token_id = t.magic_link_token_id AND NOT o.is_preview) AT TIME ZONE 'UTC',
                       'YYYY-MM-DD"T"HH24:MI:SS"Z"') AS opened_at
          FROM phone_relay_texts t, wk
         WHERE t.purpose LIKE 'remind:%' AND t.for_person_id IS NOT NULL
           AND date_trunc('week', t.created_at AT TIME ZONE 'America/New_York') = wk.week_start
         ORDER BY t.for_person_id, t.id DESC)SQL",
        {std::to_string(fhEventId)});
    for (const auto& r : relay) {
        out[r["for_person_id"].c_str()]["relay"] = {
            {"status", r["status"].c_str()},
            {"error", r["error"].is_null() ? json(nullptr) : json(r["error"].c_str())},
            {"at", r["at"].c_str()},
            {"opened_at", r["opened_at"].is_null() ? json(nullptr) : json(r["opened_at"].c_str())}};
    }
    return out;
}

RsvpBoard::SquadNoticeContext RsvpBoard::squadNoticeContext(long long matchId) {
    auto* db = Database::getInstance();
    SquadNoticeContext ctx;
    // Player-facing line, same shape as the reminders': kind label +
    // opponent, never the gcal title.
    auto ev = db->query(R"SQL(
        SELECT to_char(ge.starts_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM')
                 || ' — '
                 || CASE fe.kind WHEN 'intrasquad' THEN 'Intra Squad'
                                 ELSE 'Game' || COALESCE(' vs ' || NULLIF(BTRIM(fe.opponent), ''), '') END AS line,
               COALESCE(NULLIF(BTRIM(ge.location), ''), '') AS location,
               COALESCE(to_char(fe.arrival_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM'), '') AS arrival,
               CASE fe.kind WHEN 'intrasquad' THEN 'Intra Squad'
                            ELSE COALESCE('vs ' || NULLIF(BTRIM(fe.opponent), ''), 'Game') END AS short_event,
               to_char(ge.starts_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS time,
               CASE (ge.starts_at AT TIME ZONE 'America/New_York')::date - (now() AT TIME ZONE 'America/New_York')::date
                    WHEN 0 THEN 'today' WHEN 1 THEN 'tomorrow'
                    ELSE to_char(ge.starts_at AT TIME ZONE 'America/New_York', 'Dy') END AS day,
               -- A one-game special line on its Game reminder (mig 1003).
               COALESCE((SELECT BTRIM(n.body) FROM event_reminder_notes n WHERE n.fh_event_id = fe.id), '') AS note
          FROM fh_events fe
          JOIN gcal_events ge ON ge.id = fe.gcal_event_id
         WHERE fe.match_id = $1::int
         ORDER BY fe.id LIMIT 1)SQL", {std::to_string(matchId)});
    if (ev.empty()) return ctx;
    ctx.found   = true;
    ctx.line    = ev[0]["line"].c_str();
    ctx.where   = ev[0]["location"].c_str();
    ctx.arrival = ev[0]["arrival"].c_str();
    ctx.shortEvent = ev[0]["short_event"].c_str();
    ctx.time       = ev[0]["time"].c_str();
    ctx.day        = ev[0]["day"].c_str();
    ctx.soon       = ctx.day == "today" || ctx.day == "tomorrow";
    ctx.note       = ev[0]["note"].c_str();

    auto rows = db->query(R"SQL(
        SELECT p.id AS person_id, mr.recipient_person_id,
               ml.zone, COALESCE(last.zone, '') AS told_zone,
               COALESCE(p.first_name, '') AS player_first,
               (SELECT COALESCE(rp.first_name, '') FROM persons rp WHERE rp.id = mr.recipient_person_id) AS recipient_first,
               ph.phone_number AS phone, em.email AS email
          FROM match_lineups ml
          JOIN players pl ON pl.id = ml.player_id
          JOIN persons p ON p.id = pl.person_id
          LEFT JOIN LATERAL (
                SELECT sn.zone FROM squad_notices sn
                 WHERE sn.match_id = ml.match_id AND sn.person_id = p.id
                 ORDER BY sn.sent_at DESC LIMIT 1) last ON true
          -- One row per recipient: each parent, or the player (mig 682).
          CROSS JOIN LATERAL fh_message_recipients(p.id) mr
          CROSS JOIN LATERAL (SELECT fh_recipient_phone(mr.recipient_person_id, p.id) AS phone_number) ph
          CROSS JOIN LATERAL (SELECT fh_recipient_email(mr.recipient_person_id, p.id) AS email) em
         WHERE ml.match_id = $1::int AND ml.zone IN ('starter', 'bench', 'alternate')
         ORDER BY p.last_name, p.first_name, mr.ord)SQL", {std::to_string(matchId)});
    for (const auto& row : rows) {
        SquadRecipient r;
        r.personId          = row["person_id"].as<long long>();
        r.recipientPersonId = row["recipient_person_id"].as<long long>();
        r.zone              = row["zone"].c_str();
        r.toldZone           = row["told_zone"].c_str();
        r.playerFirstName    = row["player_first"].c_str();
        r.recipientFirstName = row["recipient_first"].c_str();
        if (!row["phone"].is_null()) r.phone = row["phone"].c_str();
        if (!row["email"].is_null()) r.email = row["email"].c_str();
        ctx.recipients.push_back(std::move(r));
    }
    return ctx;
}

bool RsvpBoard::poolRecipient(long long matchId, long long personId, SquadRecipient* out,
                              long long recipientPersonId) {
    auto rows = Database::getInstance()->query(R"SQL(
        WITH teams_of AS (
          SELECT COALESCE(
            (SELECT array_agg(DISTINCT fet.team_id) FROM fh_events fe
               JOIN fh_event_teams fet ON fet.fh_event_id = fe.id WHERE fe.match_id = $1::int),
            (SELECT array_remove(ARRAY[m.home_team_id, m.away_team_id], NULL) FROM matches m WHERE m.id = $1::int)) AS ids)
        SELECT p.id AS person_id, mr.recipient_person_id,
               COALESCE(p.first_name, '') AS player_first,
               (SELECT COALESCE(rp.first_name, '') FROM persons rp WHERE rp.id = mr.recipient_person_id) AS recipient_first,
               ph.phone_number AS phone, em.email AS email
          FROM persons p
          CROSS JOIN teams_of t
          -- One row per recipient: each parent, or the player (mig 682).
          CROSS JOIN LATERAL fh_message_recipients(p.id) mr
          CROSS JOIN LATERAL (SELECT fh_recipient_phone(mr.recipient_person_id, p.id) AS phone_number) ph
          CROSS JOIN LATERAL (SELECT fh_recipient_email(mr.recipient_person_id, p.id) AS email) em
         WHERE p.id = $2::int
           AND (EXISTS (SELECT 1 FROM team_persons tp
                         WHERE tp.person_id = p.id AND tp.removed_at IS NULL AND tp.team_id = ANY(t.ids)
                           -- Call-up-gated team (mig 605): invite-only.
                           AND NOT fh_team_callup_only(tp.team_id) AND NOT tp.invite_only)
             OR EXISTS (SELECT 1 FROM fh_event_invites i
                          JOIN fh_events fe ON fe.id = i.fh_event_id
                         WHERE fe.match_id = $1::int AND i.person_id = p.id AND i.revoked_at IS NULL))
           AND ($3::int = 0 OR mr.recipient_person_id = $3::int)
         ORDER BY mr.ord LIMIT 1)SQL",
        {std::to_string(matchId), std::to_string(personId), std::to_string(recipientPersonId)});
    if (rows.empty()) return false;
    const auto& row = rows[0];
    out->personId           = row["person_id"].as<long long>();
    out->recipientPersonId  = row["recipient_person_id"].as<long long>();
    out->zone               = "pool";
    out->playerFirstName    = row["player_first"].c_str();
    out->recipientFirstName = row["recipient_first"].c_str();
    if (!row["phone"].is_null()) out->phone = row["phone"].c_str();
    if (!row["email"].is_null()) out->email = row["email"].c_str();
    return true;
}

void RsvpBoard::logSquadNotice(long long matchId, const SquadRecipient& r, const std::string& channel,
                               const std::string& contact, long long sentByUserId) {
    Database::getInstance()->query(
        "INSERT INTO squad_notices (match_id, person_id, recipient_person_id, zone, channel, contact, sent_by_user_id) "
        "VALUES ($1::int, $2::int, $3::int, $4, $5, $6, NULLIF($7::int, 0))",
        {std::to_string(matchId), std::to_string(r.personId), std::to_string(r.recipientPersonId),
         r.zone, channel, contact, std::to_string(sentByUserId)});
}

json RsvpBoard::squadNoticeStatus(long long matchId) {
    auto* db = Database::getInstance();
    json out = json::object();
    auto counts = db->query(R"SQL(
        SELECT count(*) AS squad,
               count(*) FILTER (WHERE last.zone IS DISTINCT FROM ml.zone) AS untold
          FROM match_lineups ml
          JOIN players pl ON pl.id = ml.player_id
          LEFT JOIN LATERAL (
                SELECT sn.zone FROM squad_notices sn
                 WHERE sn.match_id = ml.match_id AND sn.person_id = pl.person_id
                 ORDER BY sn.sent_at DESC LIMIT 1) last ON true
         WHERE ml.match_id = $1::int AND ml.zone IN ('starter', 'bench', 'alternate'))SQL",
        {std::to_string(matchId)});
    out["squad"]  = counts[0]["squad"].as<int>();
    out["untold"] = counts[0]["untold"].as<int>();
    auto sent = db->query(
        "SELECT channel, to_char(max(sent_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS sent_at "
        "  FROM squad_notices WHERE match_id = $1::int GROUP BY channel",
        {std::to_string(matchId)});
    for (const auto& row : sent) out[row["channel"].c_str()] = {{"sent_at", row["sent_at"].c_str()}};

    json people = json::object();
    auto per = db->query(
        "SELECT person_id, channel, count(*) AS n, "
        "       to_char(max(sent_at) AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS sent_at, "
        "       (array_agg(zone ORDER BY sent_at DESC))[1] AS zone "
        "  FROM squad_notices WHERE match_id = $1::int GROUP BY person_id, channel",
        {std::to_string(matchId)});
    for (const auto& row : per) {
        people[row["person_id"].c_str()][row["channel"].c_str()] =
            {{"sent_at", row["sent_at"].c_str()}, {"count", row["n"].as<int>()}};
    }
    auto told = db->query(
        "SELECT DISTINCT ON (person_id) person_id, zone FROM squad_notices "
        " WHERE match_id = $1::int ORDER BY person_id, sent_at DESC",
        {std::to_string(matchId)});
    for (const auto& row : told) people[row["person_id"].c_str()]["told_zone"] = row["zone"].c_str();
    out["people"] = std::move(people);
    return out;
}
