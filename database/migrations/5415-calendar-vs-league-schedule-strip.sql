-- 5415 (2026-12-06) — the 📅 Calendar says when a game on it does not match
-- the league's own schedule.
--
-- Owner 12/06: Liga 1 home v Phoenix SCM sat on the calendar at 2:00 PM
-- while CASA had it at 10:30 AM since August; found the morning of the
-- game ("somehow we missed it on casa schedule … big problem") → "add the
-- check that flags mismatches".
--
-- The comparison already existed (mig 758 fh_official_schedule_check) but
-- nothing drew it and the league feeds were only re-read when #casa or
-- #finances opened.  Now GET /api/calendar/schedule-mismatches re-reads the
-- server-readable feeds (CASA, APSL) in the background on every Calendar
-- open and the page shows a red strip (lib/calendar-ops.js MismatchStrip),
-- silent when all is well, like the field-clash strip.
--
-- fh_schedule_mismatches(from) = the check's rows that need a human, from
-- today on, plus a FIELD comparison the check never had: the league's
-- street number and ZIP must both appear in the calendar's location.  Only
-- judged when the league gives an address and the calendar location is a
-- full address (has a ZIP) — GotSport / TeamSnap rows carry no address, so
-- those are time-checked only.  'not_in_official' is left out: friendlies
-- and scrimmages are on the calendar and on no league schedule.

CREATE OR REPLACE FUNCTION fh_schedule_mismatches(
    p_from TIMESTAMPTZ DEFAULT date_trunc('day', now() AT TIME ZONE 'America/New_York') AT TIME ZONE 'America/New_York')
RETURNS TABLE (
    team_id            INTEGER,
    team               TEXT,
    league_label       TEXT,
    state              TEXT,      -- time_differs · missing_on_calendar · cancelled_officially · field_differs
    time_differs       BOOLEAN,
    field_differs      BOOLEAN,
    official_at        TIMESTAMPTZ,
    official_status    TEXT,
    official_home      TEXT,
    official_away      TEXT,
    official_venue     TEXT,
    official_address   TEXT,
    calendar_at        TIMESTAMPTZ,
    calendar_title     TEXT,
    calendar_location  TEXT,
    gcal_event_id      BIGINT,
    fh_event_id        BIGINT,
    fixture_id         INTEGER,
    schedule_url       TEXT,
    source_read_at     TIMESTAMPTZ
) LANGUAGE sql STABLE AS $$
WITH c AS (
    SELECT k.*, f.venue_address, s.league_label, s.schedule_url, s.last_fetched_at,
           substring(f.venue_address FROM '^\s*(\d+)') AS num,
           substring(f.venue_address FROM '(\d{5})(?:-\d{4})?(?:,?\s*US)?\s*$') AS zip
      FROM fh_official_schedule_check(p_from) k
      JOIN league_fixtures f ON f.id = k.fixture_id
      JOIN league_fixture_sources s ON s.id = f.source_id
     WHERE k.state IN ('ok', 'time_differs', 'missing_on_calendar', 'cancelled_officially')
),
j AS (
    SELECT c.*,
           (c.state IN ('ok', 'time_differs')
            AND c.num IS NOT NULL AND c.zip IS NOT NULL
            AND c.calendar_location ~ '\d{5}'
            AND NOT (c.calendar_location ~ ('(^|[^0-9])' || c.num || '([^0-9]|$)')
                 AND c.calendar_location ~ ('(^|[^0-9])' || c.zip || '([^0-9]|$)'))) AS fd
      FROM c
)
SELECT j.team_id, j.team, j.league_label,
       CASE WHEN j.state = 'ok' THEN 'field_differs' ELSE j.state END,
       j.state = 'time_differs', j.fd,
       j.official_at, j.official_status, j.official_home, j.official_away, j.official_venue, j.venue_address,
       j.calendar_at, j.calendar_title, j.calendar_location, j.gcal_event_id,
       (SELECT fe.id FROM fh_events fe WHERE fe.gcal_event_id = j.gcal_event_id AND fe.kind = 'match' ORDER BY fe.id LIMIT 1),
       j.fixture_id, j.schedule_url, j.last_fetched_at
  FROM j
 WHERE j.state <> 'ok' OR j.fd
 ORDER BY j.official_at, j.team_id
$$;

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Calendar', v.label, 'calendar', v.tier, NULL, v.body, v.sort_order, true, true, false
  FROM (VALUES
    ('League check strip — title', 'mismatch_title', '⚠ Calendar does not match the league schedule', 30),
    ('League check strip — how many ({n})', 'mismatch_count', '{n} to fix', 31),
    ('League check strip — kickoff differs ({team} {day} {league} {cal_time} {official_time})', 'mismatch_time', '{team} · {day} — calendar says {cal_time}, {league} says {official_time}', 32),
    ('League check strip — field differs ({team} {day} {league} {cal_field} {official_field})', 'mismatch_field', '{team} · {day} — calendar says {cal_field}, {league} says {official_field}', 33),
    ('League check strip — league game not on the calendar ({team} {day} {league} {official_time} {official_field})', 'mismatch_missing', '{team} · {day} — {league} has a game at {official_time}, {official_field}; it is not on the calendar', 34),
    ('League check strip — league called it off ({team} {day} {league} {status})', 'mismatch_cancelled', '{team} · {day} — {league} lists this game as {status}; it is still on the calendar', 35),
    ('League check strip — the game and when the league was read ({game} {read})', 'mismatch_game', '{game} · league schedule read {read}', 36),
    ('League check strip — link to the league''s schedule', 'mismatch_link', 'league schedule', 37),
    ('League check strip — how the check works', 'mismatch_hint', 'CASA and APSL are re-read every time this page opens; youth and women''s schedules are as of their last read. Fix the Google Calendar entry, or tell the league if theirs is the wrong one.', 38)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'calendar' AND m.tier = v.tier);
