-- 5230 — 👧 U14 girls PPR Indoor budget gets the $30 assignor fee like the boys (league_fees 19, season 14).
-- Owner 12/01: "not sure of assignor fee but yes add it" → marked assumed. Budget now $200 + 10 × $25 refs + $30
-- = $480, $40 a player at 12.
BEGIN;

INSERT INTO team_fee_plans (entry_id, league_fee_id, season_id, quantity, is_assumed, note)
SELECT e.id, 19, 14, 1, true, 'Assignor, like the boys; owner not sure the girls owe it (2026-12-01)'
  FROM team_season_entries e
  JOIN teams t ON t.id = e.team_id AND t.name = 'U14 Girls Travel Winter' AND t.is_active
 WHERE e.season_id = 14
   AND NOT EXISTS (SELECT 1 FROM team_fee_plans p WHERE p.entry_id = e.id AND p.league_fee_id = 19);

INSERT INTO schema_migrations (filename) VALUES ('5230-u14-girls-assignor-fee.sql') ON CONFLICT DO NOTHING;
COMMIT;
