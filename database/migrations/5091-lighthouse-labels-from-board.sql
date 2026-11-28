-- 5091: Lighthouse's starters carried 4-3-3 labels (RB, LB, RW, LW, ST) on its 3-5-2 (3-R2) board, so its plan put two
-- men in one position. Every starter's label = his board slot's (what saving a lineup does — GameRoster::afterLineup).
BEGIN;
UPDATE game_demo_players p SET position = e->>'label'
  FROM game_demo_teams t JOIN formations f ON f.code = t.formation_code, jsonb_array_elements(f.positions_json) e
 WHERE t.id = p.team_id AND (e->>'slot')::int = p.lineup_slot AND e->>'label' <> p.position;
SELECT game_refresh_player_knows();
COMMIT;
