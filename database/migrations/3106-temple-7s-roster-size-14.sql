-- 3106 (2026-11-28): Temple 7v7 teams — roster size 14 each, bigger allowed.
--
-- Owner: "set roster size at 14" … "but allow team to be bigger of course".
-- teams.max_roster is a display target on #teams (mens-roster.js shows
-- "n/14 · x left", or "⚠" when over) and never blocks an add, so Liga 1
-- Temple's 53 just shows as over.  The men's finance-program capacity is
-- MAX(max_roster) of its teams = 35 (APSL / Liga 1), unchanged.

BEGIN;

UPDATE teams SET max_roster = 14, updated_at = now()
 WHERE slug IN ('lighthouse-mens-club-apsl-temple-a', 'lighthouse-mens-club-apsl-temple-b', 'lighthouse-mens-club-liga-1-temple');

INSERT INTO schema_migrations (filename) VALUES ('3106-temple-7s-roster-size-14.sql') ON CONFLICT DO NOTHING;
COMMIT;
