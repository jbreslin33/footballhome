-- 3112 (2026-11-28): 🧪 Trials sort = trials attended, then practices made in
-- the last 3 weeks; both figures on every youth card.
--
-- Owner: "rank them by how many saturday or sunday 'trial' they have showed to
-- and then by total practices made in last 3 weeks" … "show on card
-- attendance figures this is super important. attending in last 3 weeks.
-- attending trials total".
--
-- • selection_score_policies.recent_practice_days (21): the "last 3 weeks".
-- • fh_selection_scores gains recent_attended / recent_expected: practices
--   (not trials) in that window, same "went" rule (attendance marks, else a
--   yes RSVP) and same "only while on the team" rule as the club-year counts.
-- • The board (roster-screen-base.js) sorts 🧪 Trials by trials attended,
--   then recent practices, then A–Z, and youth cards always show the
--   board_chip_figures chip.

BEGIN;

ALTER TABLE selection_score_policies ADD COLUMN IF NOT EXISTS recent_practice_days int NOT NULL DEFAULT 21
  CHECK (recent_practice_days BETWEEN 1 AND 120);
COMMENT ON COLUMN selection_score_policies.recent_practice_days IS
  'Window for the "practices in the last N days" figure on team boards (mig 3112; 21 = 3 weeks).';

DROP FUNCTION IF EXISTS fh_selection_scores(integer[]);
CREATE FUNCTION fh_selection_scores(p_person_ids integer[])
 RETURNS TABLE(person_id integer, attended integer, expected integer, trials integer, trials_held integer,
               rsvp_answered integer, rsvp_asked integer, recent_attended integer, recent_expected integer)
 LANGUAGE sql STABLE
AS $function$
  WITH pol AS (
    SELECT * FROM selection_score_policies WHERE club_id = 134 AND effective_from <= CURRENT_DATE
     ORDER BY effective_from DESC, id DESC LIMIT 1
  ), w AS (
    SELECT make_timestamptz(extract(year FROM (now() AT TIME ZONE 'America/New_York')
                                              - make_interval(months => pol.window_start_month - 1))::int,
                            pol.window_start_month, 1, 0, 0, 0, 'America/New_York') AS from_at,
           now() - make_interval(days => pol.recent_practice_days) AS recent_at,
           pol.trial_title_pattern AS pat
      FROM pol
  ), ev AS MATERIALIZED (   -- his teams' past practices + games, only while he was on the team
    SELECT DISTINCT tp.person_id, e.id AS event_id, e.kind, (g.summary ~* w.pat) AS is_trial,
           (g.starts_at >= w.recent_at) AS is_recent, (g.starts_at >= w.from_at) AS in_year
      FROM team_persons tp
      JOIN fh_event_teams et ON et.team_id = tp.team_id
      JOIN fh_events e       ON e.id = et.fh_event_id AND e.kind IN ('practice', 'match')
      JOIN gcal_events g     ON g.id = e.gcal_event_id
      , w
     WHERE tp.person_id = ANY (p_person_ids)
       AND g.starts_at >= LEAST(w.from_at, w.recent_at) AND g.starts_at < now()
       AND g.deleted_at IS NULL AND COALESCE(g.status, '') <> 'cancelled'
       AND (tp.joined_at IS NULL OR tp.joined_at < '1971-01-01' OR g.starts_at >= date_trunc('day', tp.joined_at))
       AND (tp.removed_at IS NULL OR g.starts_at < tp.removed_at)
  ), went AS (
    SELECT ev.person_id, ev.kind, ev.is_trial, ev.is_recent, ev.in_year,
           EXISTS (SELECT 1 FROM fh_event_rsvps v WHERE v.fh_event_id = ev.event_id
                     AND v.person_id = ev.person_id) AS answered,
           CASE WHEN EXISTS (SELECT 1 FROM fh_event_attendance a WHERE a.fh_event_id = ev.event_id)
                THEN EXISTS (SELECT 1 FROM fh_event_attendance a WHERE a.fh_event_id = ev.event_id
                               AND a.person_id = ev.person_id AND a.status IN ('present', 'late'))
                ELSE EXISTS (SELECT 1 FROM fh_event_rsvps v WHERE v.fh_event_id = ev.event_id
                               AND v.person_id = ev.person_id AND v.response = 'yes') END AS went
      FROM ev
  )
  SELECT person_id,
         count(*) FILTER (WHERE in_year AND kind = 'practice' AND went AND NOT is_trial)::int,
         count(*) FILTER (WHERE in_year AND kind = 'practice' AND NOT is_trial)::int,
         count(*) FILTER (WHERE in_year AND kind = 'practice' AND went AND is_trial)::int,
         count(*) FILTER (WHERE in_year AND kind = 'practice' AND is_trial)::int,
         count(*) FILTER (WHERE in_year AND answered)::int,
         count(*) FILTER (WHERE in_year)::int,
         count(*) FILTER (WHERE is_recent AND kind = 'practice' AND went AND NOT is_trial)::int,
         count(*) FILTER (WHERE is_recent AND kind = 'practice' AND NOT is_trial)::int
    FROM went GROUP BY person_id
$function$;

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Roster sheet', l, 'roster_sheet', t, NULL, b, o, true, true, false
  FROM (VALUES
    ('board_chip_figures',     'Youth card chip — trials attended, practices in the last N weeks ({trials} {recent} {recent_of} {weeks})',
                               '🧪 {trials} trials · 📊 {recent}/{recent_of} last {weeks} wks', 1046),
    ('board_chip_figures_tip', 'Hover on the youth card figures chip ({trials} {trials_held} {recent} {recent_of} {weeks})',
                               'Trials attended: {trials} of {trials_held} · Practices in the last {weeks} weeks: {recent} of {recent_of}', 1047)
  ) AS v(t, l, b, o)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'roster_sheet' AND m.tier = v.t);

INSERT INTO schema_migrations (filename) VALUES ('3112-selection-recent-practices-and-card-figures.sql') ON CONFLICT DO NOTHING;
COMMIT;
