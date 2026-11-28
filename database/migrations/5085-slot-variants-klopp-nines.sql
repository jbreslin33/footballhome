-- 5085: one position, several VARIANTS (owner 11/28: "Klopp or others could have diff 9s right within their
-- formation … its basically pointed diff things gets diff behaviour" · "yes build it, firmino and origi as the two 9s").
--   game_classes.variant ('' = the position itself). Variants are sibling classes of the same plan + slot, each
--   extending the position class. Who is playing picks the variant: the one whose role he rates best in
--   (game_demo_player_roles) — a team sheet override can come later. No man (the page, the catalogue): the first.
--   Klopp_433_9 keeps what every Klopp 9 does (leads the counter-press); Klopp_433_9_firmino = the false 9 who drops
--   onto their 6; Klopp_433_9_origi = the runner who stays on their centre-backs and goes in behind.
--   Also: a man's position is found by its LABEL first (Liverpool's sheet numbers slots like a 4-2-3-1, so Firmino's
--   lineup slot 11 is the LW on the 4-3-3 board — his ST is slot 10).
--   Origi joins Liverpool's 15/16 bench (#27, he was in that squad); his attributes are estimates, like the archetypes.
BEGIN;
ALTER TABLE game_classes ADD COLUMN variant text NOT NULL DEFAULT '';
DROP INDEX game_classes_plan_slot;
CREATE UNIQUE INDEX game_classes_plan_slot ON game_classes (plan_id, slot, variant) WHERE plan_id IS NOT NULL;

-- the two 9s, extending Klopp's 9
INSERT INTO game_classes (kind, code, title, note, formation_code, plan_id, slot, number, parent_id, variant, sort_order)
SELECT 'slot', s.code || '_' || v.k, s.title || ' — ' || v.t, v.n, s.formation_code, s.plan_id, s.slot, s.number, s.id, v.k, v.o
  FROM game_classes s, (VALUES
    ('firmino', 'Firmino', 'the false 9: drops off their centre-back onto their 6 and links the front three', 1),
    ('origi',   'Origi',   'the runner: stays on their centre-backs, presses from the front, goes in behind', 2)) v(k, t, n, o)
 WHERE s.code = 'klopp433_9';

-- everything the 9 had was Firmino's job: it moves to his variant
UPDATE game_class_vars SET class_id = (SELECT id FROM game_classes WHERE code = 'klopp433_9_firmino')
 WHERE class_id = (SELECT id FROM game_classes WHERE code = 'klopp433_9');
UPDATE game_class_methods SET class_id = (SELECT id FROM game_classes WHERE code = 'klopp433_9_firmino')
 WHERE class_id = (SELECT id FROM game_classes WHERE code = 'klopp433_9');
-- what every Klopp 9 does
INSERT INTO game_class_methods (class_id, position, method, concept_id, how)
SELECT id, '', 'counter_press', 16, 'first man in when we lose it: win it back in the first seconds' FROM game_classes WHERE code = 'klopp433_9';
-- Origi's 9
INSERT INTO game_class_vars (class_id, position, var, value, note, against)
SELECT c.id, '', v.var, v.val::jsonb, v.note, v.ag FROM game_classes c, (VALUES
  ('role',            '"r_striker"',          'a striker, not a false 9', ''),
  ('spot',            '{"x": 50, "y": 70}',   'high, on the shoulder of their centre-backs', ''),
  ('direct_opponent', '"their CB·3"',         'stays on their centre-backs: pins them, the 8s take their 6', ''),
  ('direct_opponent', '"their CB·3"',         'pins their back two; the 10 drops onto their 6s', '4-2-3-1')) v(var, val, note, ag)
 WHERE c.code = 'klopp433_9_origi';
INSERT INTO game_class_methods (class_id, position, method, concept_id, how)
SELECT c.id, '', v.m, v.cid, v.how FROM game_classes c, (VALUES
  ('out_of_possession', NULL::smallint, 'stay on their centre-backs, curve his run to push the ball one way'),
  ('angle',             NULL,           'hide the pass between their centre-backs'),
  ('in_possession',     30::smallint,   'run in behind on their blind side')) v(m, cid, how)
 WHERE c.code = 'klopp433_9_origi';
INSERT INTO game_class_member_types (kind, name, type, params, doc) VALUES
 ('method', 'counter_press', 'void', 'Turnover t', 'what he does the moment we lose it'),
 ('method', 'in_possession', 'RoleState', 'Situation s', 'his job when we have it')
ON CONFLICT (kind, name) DO NOTHING;

-- Origi: Liverpool 15/16 bench, #27 (attribute numbers are estimates: a young, quick, strong runner)
INSERT INTO game_classes (kind, code, title, parent_id, note, sort_order)
SELECT 'player', 'p_origi', 'Divock Origi', id, 'Liverpool 2015/16 — attributes estimated', 16 FROM game_classes WHERE code = 'p_striker';
INSERT INTO game_class_vars (class_id, position, var, value)
SELECT (SELECT id FROM game_classes WHERE code = 'p_origi'), '', v, to_jsonb(n) FROM (VALUES
  ('pace', 86), ('acceleration', 84), ('strength', 76), ('finishing', 70), ('pressing', 74), ('stamina', 78),
  ('heading', 68), ('first_touch', 66), ('dribbling', 68), ('passing', 56), ('reading', 58)) t(v, n);
INSERT INTO game_demo_players (team_id, shirt, name, max_speed_cms, position, lineup_tier, player_class_id)
SELECT 19, 27, 'Divock Origi', 920, 'SUB', 'bench', id FROM game_classes WHERE code = 'p_origi'
ON CONFLICT DO NOTHING;
INSERT INTO game_demo_player_roles (team_id, shirt, role_class_id, proficiency, source)
SELECT 19, 27, id, p, 'curated' FROM game_classes c, (VALUES ('r_striker', 74), ('r_false9_klopp', 38)) v(code, p) WHERE c.code = v.code
ON CONFLICT (team_id, shirt, role_class_id) DO UPDATE SET proficiency = EXCLUDED.proficiency, source = 'curated';

-- the board slot a man stands in: his label first, then his sheet number
CREATE OR REPLACE FUNCTION game_plan_board_slot(p_plan integer, p_pos text, p_slot integer) RETURNS integer LANGUAGE sql STABLE AS $$
  SELECT coalesce(
    (SELECT (s->>'slot')::int FROM game_classes c JOIN formations f ON f.code = c.formation_code, jsonb_array_elements(f.positions_json) s
      WHERE c.id = p_plan AND s->>'label' = p_pos ORDER BY ((s->>'slot')::int = p_slot) DESC, (s->>'slot')::int LIMIT 1), p_slot)
$$;
-- the class a man plays from: the nearest position class up the plan chain, then the variant whose role he rates best in
CREATE OR REPLACE FUNCTION game_slot_class(p_plan integer, p_pos text, p_slot integer, p_team integer DEFAULT NULL, p_shirt integer DEFAULT NULL)
RETURNS integer LANGUAGE sql STABLE AS $$
  WITH RECURSIVE pch AS (SELECT id, parent_id, 0 AS depth FROM game_classes WHERE id = p_plan
                         UNION ALL SELECT c.id, c.parent_id, pch.depth + 1 FROM pch JOIN game_classes c ON c.id = pch.parent_id),
  bs AS (SELECT game_plan_board_slot(p_plan, p_pos, p_slot) AS slot),
  base AS (SELECT s.id, s.plan_id FROM pch JOIN game_classes s ON s.plan_id = pch.id AND s.slot = (SELECT slot FROM bs) AND s.variant = ''
            ORDER BY pch.depth LIMIT 1),
  var AS (SELECT v.id, v.sort_order FROM game_classes v, base WHERE v.plan_id = base.plan_id AND v.slot = (SELECT slot FROM bs) AND v.variant <> ''),
  up AS (SELECT var.id AS vid, var.id AS cid, 0 AS d FROM var
         UNION ALL SELECT up.vid, c.parent_id, up.d + 1 FROM up JOIN game_classes c ON c.id = up.cid WHERE c.parent_id IS NOT NULL),
  vrole AS (SELECT DISTINCT ON (up.vid) up.vid, gv.value #>> '{}' AS role FROM up JOIN game_class_vars gv ON gv.class_id = up.cid
             AND gv.var = 'role' AND gv.against = '' ORDER BY up.vid, up.d),
  pick AS (SELECT var.id FROM var LEFT JOIN vrole ON vrole.vid = var.id
             LEFT JOIN game_classes rc ON rc.code = vrole.role
             LEFT JOIN game_demo_player_roles pr ON pr.team_id = p_team AND pr.shirt = p_shirt AND pr.role_class_id = rc.id
            ORDER BY coalesce(pr.proficiency, -1) DESC, var.sort_order LIMIT 1)
  SELECT coalesce((SELECT id FROM pick), (SELECT id FROM base))
$$;
CREATE OR REPLACE FUNCTION game_plan_slot_cards(p_plan integer, p_pos text, p_slot integer, p_team integer, p_shirt integer)
RETURNS TABLE(method text, concept_id smallint) LANGUAGE sql STABLE AS $$
  WITH RECURSIVE pch AS (SELECT id, parent_id, 0 AS depth FROM game_classes WHERE id = p_plan
                         UNION ALL SELECT c.id, c.parent_id, pch.depth + 1 FROM pch JOIN game_classes c ON c.id = pch.parent_id),
  sch AS (SELECT id, parent_id, 0 AS d FROM game_classes WHERE id = game_slot_class(p_plan, p_pos, p_slot, p_team, p_shirt)
          UNION ALL SELECT c.id, c.parent_id, sch.d + 1 FROM sch JOIN game_classes c ON c.id = sch.parent_id),
  cand AS (SELECT m.method, m.concept_id, sch.d AS depth, 0 AS rk FROM sch JOIN game_class_methods m ON m.class_id = sch.id
           UNION ALL
           SELECT m.method, m.concept_id, pch.depth, 1 FROM pch JOIN game_class_methods m ON m.class_id = pch.id AND m.position = '')
  SELECT DISTINCT ON (method) method, concept_id FROM cand ORDER BY method, rk, depth
$$;
CREATE OR REPLACE FUNCTION game_plan_slot_cards(p_plan integer, p_pos text, p_slot integer)
RETURNS TABLE(method text, concept_id smallint) LANGUAGE sql STABLE AS $$
  SELECT * FROM game_plan_slot_cards(p_plan, p_pos, p_slot, NULL, NULL)
$$;
-- the man's own cards: pass who he is, so his variant counts
DO $$
DECLARE src text;
BEGIN
  src := pg_get_functiondef('game_refresh_player_knows'::regproc);
  IF position('game_plan_slot_cards(t.plan_class_id, p.position, p.lineup_slot)' IN src) = 0 THEN RAISE EXCEPTION 'knows call not found'; END IF;
  EXECUTE replace(src, 'game_plan_slot_cards(t.plan_class_id, p.position, p.lineup_slot)', 'game_plan_slot_cards(t.plan_class_id, p.position, p.lineup_slot, p.team_id, p.shirt)');
  src := pg_get_functiondef('game_slot_understanding'::regproc);
  IF position('COALESCE(p_slot, me.lineup_slot))' IN src) = 0 THEN RAISE EXCEPTION 'understanding call not found'; END IF;
  EXECUTE replace(src, 'COALESCE(p_slot, me.lineup_slot))', 'COALESCE(p_slot, me.lineup_slot), p_team, p_shirt)');
END $$;
SELECT game_refresh_player_roles();
SELECT game_refresh_player_knows();

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: variants', 'taxonomy', 'cls_variants', 'Variants — who plays there picks one (the role he rates best in)', 911, true, false),
 ('Football', 'Taxonomy — classes: picked by', 'taxonomy', 'cls_picked_by', 'picked by', 912, true, false),
 ('Football', 'Taxonomy — classes: plays variant', 'taxonomy', 'cls_plays_variant', 'In {plan} he plays {variant} ({role} {p})', 913, true, false);
COMMIT;
