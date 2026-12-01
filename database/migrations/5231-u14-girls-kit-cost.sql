-- 5231 — 👧 U14 girls kits on the PPR Indoor budget.
-- Owner 12/01: "kits would be 5 per shirt but we need home and away. also socks 5, numbers 5, shorts 5".
-- A kit = home shirt $5 + away shirt $5 + socks $5 + numbers $5 + shorts $5 = $25 a player. Same shape as the
-- men's kit line (league_fees kit, per_player, mig 1333): a rate row on PPR Indoor 2026–27 (season 14) scoped to
-- the U14 Girls division so no other team picks it up, and a plan line × 12 players (roster max, assumed).
-- Budget: $480 league/refs/assignor + $300 kits = $780, $65 a player.
BEGIN;

INSERT INTO league_fees (season_id, fee_kind, unit, amount_usd, is_assumed, division_id, note)
SELECT 14, 'kit', 'per_player', 25.00, false, d.id,
       'Girls kit: home shirt $5 + away shirt $5 + socks $5 + numbers $5 + shorts $5 (owner 2026-12-01)'
  FROM league_divisions d
 WHERE d.season_id = 14 AND d.name = 'U14 Girls'
   AND NOT EXISTS (SELECT 1 FROM league_fees f WHERE f.season_id = 14 AND f.fee_kind = 'kit' AND f.division_id = d.id);

INSERT INTO team_fee_plans (entry_id, league_fee_id, season_id, quantity, is_assumed, note)
SELECT e.id, f.id, 14, 12, true, '12 players (roster max)'
  FROM team_season_entries e
  JOIN league_fees f ON f.season_id = 14 AND f.fee_kind = 'kit' AND f.division_id = e.division_id
 WHERE e.season_id = 14
   AND e.team_id = (SELECT id FROM teams WHERE name = 'U14 Girls Travel Winter' AND is_active)
   AND NOT EXISTS (SELECT 1 FROM team_fee_plans p WHERE p.entry_id = e.id AND p.league_fee_id = f.id);

INSERT INTO schema_migrations (filename) VALUES ('5231-u14-girls-kit-cost.sql') ON CONFLICT DO NOTHING;
COMMIT;
