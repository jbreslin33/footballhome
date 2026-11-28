-- 3103 (2026-11-28): Temple 7s counts in the budget — 2 teams.
--
-- Owner: "yes switch budget on at 2 teams".  Entry 34 (Winter 2027, on team
-- 959, now APSL Temple, mig 3102) was an is_option entry with team_count 3
-- (mig 1348), so never counted.  It is now a real planned entry for the two
-- sides Lighthouse enters (APSL Temple = A, Liga 1 Temple = C), one fee
-- plan × team_count as before:
--   entry $829 early bird × 2 = $1,658
--   refs  5 × $30 × 2         =   $300
--   total                       $1,958
-- Both teams share this one entry (fees are per team × team_count).

BEGIN;

UPDATE team_season_entries
   SET is_option = false, team_count = 2,
       note = 'Winter 2027 — APSL Temple (A) + Liga 1 Temple (C)'
 WHERE id = 34 AND team_id = 959;

INSERT INTO schema_migrations (filename) VALUES ('3103-temple-7s-budget-on-two-teams.sql') ON CONFLICT DO NOTHING;
COMMIT;
