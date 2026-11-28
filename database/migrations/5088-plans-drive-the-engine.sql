-- 5088: plans drive the engine — the database half (owner 11/28: "build it all").
--   1. lineDepth → defensiveLine: a Line from THEIR goal like every other line (owner: "lineDepth what is this in
--      formations?"). Was % of the pitch from our goal; 18 % → 18.9 m from ours → 86.1 m from theirs.
--   2. Liverpool lines up in the 4-3-3 its plan (Klopp's) is drawn on — it was a 4-2-3-1 in the engine, out of sync.
--   3. Benteke and Sturridge get real role ratings (estimates), so the 9 they would play is the right one.
--   4. The team sheet can pick a variant: game_demo_players.slot_class_id beats the role ratings.
--   5. game_team_plan(team, against): everything the engine and the HUD read, one row a starter.
--   6. physics.plan.drive = 1 here (the live game). The harness DB has no row → plans off → goldens stay.
BEGIN;
-- 1
UPDATE game_class_vars SET var = 'defensive_line',
       value = jsonb_build_object('expr', 'length − ' || round((value #>> '{}')::numeric * 1.05, 1), 'm', round(105 - (value #>> '{}')::numeric * 1.05, 1)),
       note = 'how high our back line holds — ≈' || round((value #>> '{}')::numeric * 1.05) || ' m from our goal'
 WHERE var = 'line_depth';
UPDATE game_class_member_types SET name = 'defensive_line', type = 'Line', unit = 'm',
       doc = 'how high our back line holds, measured from their goal like every line' WHERE kind = 'var' AND name = 'line_depth';

-- 2  (4-3-3 board: 6 CM = the 8 · 7 CM = the 6 · 8 CM = the 10 · 9 RW · 10 ST · 11 LW)
UPDATE game_demo_teams SET formation_code = '4-3-3' WHERE id = 19;
UPDATE game_demo_players SET lineup_slot = NULL WHERE team_id = 19 AND shirt IN (23, 21, 20, 33, 11, 10);
UPDATE game_demo_players p SET lineup_slot = v.slot, position = v.pos
  FROM (VALUES (23, 6, 'CM'), (21, 7, 'CM'), (20, 8, 'CM'), (33, 9, 'RW'), (11, 10, 'ST'), (10, 11, 'LW')) v(shirt, slot, pos)
 WHERE p.team_id = 19 AND p.shirt = v.shirt;

-- 3  (estimates, like Origi's: Benteke the target man, Sturridge the poacher)
INSERT INTO game_demo_player_roles (team_id, shirt, role_class_id, proficiency, source)
SELECT 19, v.shirt, c.id, v.p, 'curated' FROM game_classes c JOIN (VALUES
  (9, 'r_target_man', 82), (9, 'r_the9', 76), (9, 'r_striker', 72), (9, 'r_false9_klopp', 30),
  (15, 'r_poacher', 84), (15, 'r_striker', 82), (15, 'r_second_striker', 76), (15, 'r_false9_klopp', 52)) v(shirt, code, p) ON v.code = c.code
ON CONFLICT (team_id, shirt, role_class_id) DO UPDATE SET proficiency = EXCLUDED.proficiency, source = 'curated';

-- 4
ALTER TABLE game_demo_players ADD COLUMN slot_class_id integer REFERENCES game_classes(id) ON DELETE SET NULL;
CREATE OR REPLACE FUNCTION game_slot_class(p_plan integer, p_pos text, p_slot integer, p_team integer DEFAULT NULL, p_shirt integer DEFAULT NULL)
RETURNS integer LANGUAGE sql STABLE AS $$
  WITH RECURSIVE pch AS (SELECT id, parent_id, 0 AS depth FROM game_classes WHERE id = p_plan
                         UNION ALL SELECT c.id, c.parent_id, pch.depth + 1 FROM pch JOIN game_classes c ON c.id = pch.parent_id),
  bs AS (SELECT game_plan_board_slot(p_plan, p_pos, p_slot) AS slot),
  base AS (SELECT s.id, s.plan_id FROM pch JOIN game_classes s ON s.plan_id = pch.id AND s.slot = (SELECT slot FROM bs) AND s.variant = ''
            ORDER BY pch.depth LIMIT 1),
  var AS (SELECT v.id, v.sort_order FROM game_classes v, base WHERE v.plan_id = base.plan_id AND v.slot = (SELECT slot FROM bs) AND v.variant <> ''),
  sheet AS (SELECT p.slot_class_id AS id FROM game_demo_players p JOIN var ON var.id = p.slot_class_id
             WHERE p.team_id = p_team AND p.shirt = p_shirt),                       -- the team sheet's call wins
  up AS (SELECT var.id AS vid, var.id AS cid, 0 AS d FROM var
         UNION ALL SELECT up.vid, c.parent_id, up.d + 1 FROM up JOIN game_classes c ON c.id = up.cid WHERE c.parent_id IS NOT NULL),
  vrole AS (SELECT DISTINCT ON (up.vid) up.vid, gv.value #>> '{}' AS role FROM up JOIN game_class_vars gv ON gv.class_id = up.cid
             AND gv.var = 'role' AND gv.against = '' ORDER BY up.vid, up.d),
  pick AS (SELECT var.id FROM var LEFT JOIN vrole ON vrole.vid = var.id
             LEFT JOIN game_classes rc ON rc.code = vrole.role
             LEFT JOIN game_demo_player_roles pr ON pr.team_id = p_team AND pr.shirt = p_shirt AND pr.role_class_id = rc.id
            ORDER BY coalesce(pr.proficiency, -1) DESC, var.sort_order LIMIT 1)
  SELECT coalesce((SELECT id FROM sheet), (SELECT id FROM pick), (SELECT id FROM base))
$$;
CREATE OR REPLACE FUNCTION game_players_slot_class_trg() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN PERFORM game_refresh_player_knows(); RETURN NULL; END $$;
CREATE TRIGGER game_demo_players_slot_class AFTER UPDATE OF slot_class_id ON game_demo_players
  FOR EACH STATEMENT EXECUTE FUNCTION game_players_slot_class_trg();

-- 5  one var up a class chain: the nearest class wins; in a class, the row against p_against beats the any-formation one
CREATE OR REPLACE FUNCTION game_class_var(p_class integer, p_var text, p_against text DEFAULT '') RETURNS jsonb LANGUAGE sql STABLE AS $$
  WITH RECURSIVE ch AS (SELECT id, parent_id, 0 AS d FROM game_classes WHERE id = p_class
                        UNION ALL SELECT c.id, c.parent_id, ch.d + 1 FROM ch JOIN game_classes c ON c.id = ch.parent_id)
  SELECT v.value FROM ch JOIN game_class_vars v ON v.class_id = ch.id AND v.var = p_var AND v.position = ''
   WHERE v.against IN ('', coalesce(p_against, '')) ORDER BY ch.d, (v.against <> '') DESC LIMIT 1
$$;
-- "their CB·3" / {"their":"LB"} / "their 6" → the shirt number of that man in their formation
CREATE OR REPLACE FUNCTION game_their_number(p_value jsonb, p_against text) RETURNS integer LANGUAGE sql STABLE AS $$
  WITH t AS (SELECT regexp_replace(coalesce(p_value->>'their', p_value #>> '{}'), '^their ', '') AS s),
  p AS (SELECT s, split_part(s, '·', 1) AS label, nullif(split_part(s, '·', 2), '')::int AS slot FROM t)
  SELECT CASE WHEN p.s ~ '^\d+$' THEN p.s::int ELSE
    (SELECT r.number FROM formations f, jsonb_array_elements(f.positions_json) e
       JOIN formation_slot_roles r ON r.formation_code = p_against AND r.slot = (e->>'slot')::int
      WHERE f.code = p_against AND e->>'label' = p.label AND (p.slot IS NULL OR (e->>'slot')::int = p.slot)
      ORDER BY (e->>'slot')::int LIMIT 1) END
    FROM p WHERE p_value IS NOT NULL AND jsonb_typeof(p_value) IN ('string', 'object')
$$;
CREATE OR REPLACE FUNCTION game_team_plan(p_team text, p_against text)
RETURNS TABLE(ord integer, shirt integer, name text, plan text, slot_class text, variant text, role text,
              spot_x integer, spot_y integer, their_number integer, their_man text,
              engage_m numeric, defensive_line_m numeric, line_shift_m numeric)
LANGUAGE sql STABLE AS $$
  WITH t AS (SELECT t.id, t.plan_class_id AS plan FROM game_demo_teams t WHERE t.name = p_team AND t.plan_class_id IS NOT NULL),
  root AS (SELECT id FROM (WITH RECURSIVE ch AS (SELECT id, parent_id, 0 AS d FROM game_classes WHERE id = (SELECT plan FROM t)
                            UNION ALL SELECT c.id, c.parent_id, ch.d + 1 FROM ch JOIN game_classes c ON c.id = ch.parent_id)
                           SELECT id, d FROM ch ORDER BY d DESC LIMIT 1) r),
  team AS (SELECT (SELECT id FROM t) AS tid, (SELECT plan FROM t) AS plan,
                  game_class_var((SELECT plan FROM t), 'line_of_engagement', p_against) AS loe,
                  (game_class_var((SELECT plan FROM t), 'defensive_line', p_against) ->> 'm')::numeric AS dl,
                  (game_class_var((SELECT id FROM root), 'defensive_line', p_against) ->> 'm')::numeric AS dl_root),
  men AS (SELECT p.*, row_number() OVER (ORDER BY p.lineup_slot NULLS LAST, p.shirt)::int - 1 AS o,
                 game_slot_class(team.plan, p.position, p.lineup_slot, p.team_id, p.shirt) AS sc
            FROM game_demo_players p, team WHERE p.team_id = team.tid AND p.lineup_slot IS NOT NULL)
  SELECT m.o, m.shirt, m.name, pl.title, s.title, nullif(s.variant, ''),
         (SELECT title FROM game_classes WHERE code = game_class_var(m.sc, 'role', p_against) #>> '{}'),
         (game_class_var(m.sc, 'spot', p_against) ->> 'x')::int, (game_class_var(m.sc, 'spot', p_against) ->> 'y')::int,
         game_their_number(game_class_var(m.sc, 'direct_opponent', p_against), p_against),
         coalesce(game_class_var(m.sc, 'direct_opponent', p_against) ->> 'their', game_class_var(m.sc, 'direct_opponent', p_against) #>> '{}'),
         (SELECT (v.value ->> 'm')::numeric FROM game_classes pc JOIN game_class_vars v ON v.class_id = pc.id
           WHERE pc.code = team.loe ->> 'ref' AND v.var = team.loe ->> 'var'),
         team.dl, team.dl_root - team.dl
    FROM men m, team JOIN game_classes pl ON pl.id = team.plan LEFT JOIN game_classes s ON true
   WHERE s.id = m.sc ORDER BY m.o
$$;

-- 6
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'plan', 'drive', 1, 'bool', 'plans drive the players: spots, direct opponents, line of engagement, defensive line (mig 5088)')
ON CONFLICT DO NOTHING;

SELECT game_refresh_player_knows();
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Game HUD — plan line', 'game_hud', 'hud_plan', '{plan} · {slot}', 1, true, false),
 ('Football', 'Game HUD — plan detail', 'game_hud', 'hud_plan_detail', 'role {role} · his man {man} · presses from {engage} m out · back line {line} m out', 2, true, false);
COMMIT;
