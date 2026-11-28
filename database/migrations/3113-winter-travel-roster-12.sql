-- 3113 (2026-11-28): ❄️ U10 / U12 Travel Winter — 12-person rosters.
--
-- Owner: "we want most committed on the 12 person rosters for u10 and u12 so
-- the teams is where we sort".  Rank in the ❄️ U10 / ❄️ U12 practice groups
-- (🧪 Trials sort: trials attended, then practices in the last 3 weeks — mig
-- 3112), then move the top 12 onto these teams.  max_roster 12 shows
-- "n/12 · x left" on #teams (⚠ when over); it never blocks an add.

BEGIN;
UPDATE teams SET max_roster = 12, updated_at = now() WHERE id IN (964, 965);
INSERT INTO schema_migrations (filename) VALUES ('3113-winter-travel-roster-12.sql') ON CONFLICT DO NOTHING;
COMMIT;
