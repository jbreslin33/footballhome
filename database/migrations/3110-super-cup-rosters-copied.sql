-- 3110 (2026-11-28): Super Cup rosters copied from the league teams.
--
-- Owner: "copy apsl guys to apsl super cup and liga 1 guys to liga 1 super cup".
--   APSL (35)    → Super Cup APSL (976)
--   Liga 1 (120) → Super Cup Liga 1 (977)
-- A copy: every active row on the source team, with its per-team squad status
-- (🪑 Reserves stays Reserves), as a new row — the league teams are untouched.
-- A man on both APSL and Liga 1 (8 today) is on both Super Cup teams, as he is
-- on both league teams.  APSL Reserves (938) is its own team and is not copied.
-- roster_status_id 1 = Not on Roster (internal squads, as migs 2251 / 3104).
-- Re-runnable.

BEGIN;

INSERT INTO team_persons (team_id, person_id, roster_status_id, squad_status_id)
SELECT m.dest, tp.person_id, 1, tp.squad_status_id
  FROM (VALUES (35, 976), (120, 977)) m(src, dest)
  JOIN team_persons tp ON tp.team_id = m.src AND tp.removed_at IS NULL
 WHERE NOT EXISTS (SELECT 1 FROM team_persons x WHERE x.team_id = m.dest AND x.person_id = tp.person_id AND x.removed_at IS NULL);

INSERT INTO schema_migrations (filename) VALUES ('3110-super-cup-rosters-copied.sql') ON CONFLICT DO NOTHING;
COMMIT;
