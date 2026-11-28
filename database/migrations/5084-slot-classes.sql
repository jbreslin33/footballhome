-- 5084: every numbered position in a plan is a CLASS (owner 11/28: "formations are made up 'positions' … it needs to
-- have positions together to create the 'shape' … each 'number' position should have a class. Generic_433_9 right?
-- then that itself could be extended or lets say Klopp_433 can just use the Generic_433_9 by default").
--   game_classes kind 'slot': plan_id = the plan it belongs to (outer class), slot = its board slot, number = the shirt
--   number that slot wears (formation_slot_roles). Code <plan>_<number>, e.g. g433_9.
--   Root plans get all 11. A child plan gets a slot class ONLY where it changes the job; it extends the nearest one up
--   its plan chain (Klopp_433_9 extends Generic_433_9). Every other slot it simply uses its parent's.
--   Every 'RW.x' member moves into its slot class (position ''); team-wide members stay on the plan.
BEGIN;
ALTER TABLE game_classes DROP CONSTRAINT game_classes_kind_check;
ALTER TABLE game_classes ADD CONSTRAINT game_classes_kind_check CHECK (kind IN ('pitch', 'plan', 'slot', 'role', 'player'));
ALTER TABLE game_classes ADD COLUMN plan_id integer REFERENCES game_classes(id) ON DELETE CASCADE,
                         ADD COLUMN slot smallint, ADD COLUMN number smallint;
CREATE UNIQUE INDEX game_classes_plan_slot ON game_classes (plan_id, slot) WHERE plan_id IS NOT NULL;

-- the board slots of every plan's formation, with the label key members used ('ST', or 'ST#10' when the label repeats)
CREATE TEMP TABLE bs AS
SELECT c.id AS plan_id, c.code AS plan_code, c.title AS plan_title, c.parent_id AS plan_parent, c.formation_code,
       (s->>'slot')::smallint AS slot, s->>'label' AS label, r.number, r.role AS slot_role,
       count(*) OVER (PARTITION BY c.id, s->>'label') AS n
  FROM game_classes c JOIN formations f ON f.code = c.formation_code CROSS JOIN LATERAL jsonb_array_elements(f.positions_json) s
  LEFT JOIN formation_slot_roles r ON r.formation_code = c.formation_code AND r.slot = (s->>'slot')::smallint
 WHERE c.kind = 'plan';

-- 1. root plans: all 11
INSERT INTO game_classes (kind, code, title, note, formation_code, plan_id, slot, number, sort_order)
SELECT 'slot', plan_code || '_' || coalesce(number, slot), plan_title || ' · ' || coalesce(number, slot),
       label || coalesce(' — ' || slot_role, ''), formation_code, plan_id, slot, number, slot
  FROM bs WHERE plan_parent IS NULL;

-- 2. child plans: a slot class only where the plan has members for that slot (walk plans root-down so parents exist)
CREATE TEMP TABLE touched AS
SELECT DISTINCT b.plan_id, b.slot FROM bs b
  JOIN (SELECT class_id, position FROM game_class_vars WHERE position <> '' UNION SELECT class_id, position FROM game_class_methods WHERE position <> '') m
    ON m.class_id = b.plan_id AND (m.position = b.label OR m.position = b.label || '#' || b.slot)
 WHERE b.plan_parent IS NOT NULL;
DO $$
DECLARE r record; par integer;
BEGIN
  FOR r IN WITH RECURSIVE d AS (SELECT id, 0 AS depth FROM game_classes WHERE kind = 'plan' AND parent_id IS NULL
                                UNION ALL SELECT c.id, d.depth + 1 FROM game_classes c JOIN d ON c.parent_id = d.id)
           SELECT b.*, d.depth FROM touched t JOIN bs b ON b.plan_id = t.plan_id AND b.slot = t.slot JOIN d ON d.id = b.plan_id ORDER BY d.depth
  LOOP
    WITH RECURSIVE up AS (SELECT r.plan_parent AS id, 1 AS k UNION ALL SELECT c.parent_id, up.k + 1 FROM up JOIN game_classes c ON c.id = up.id WHERE c.parent_id IS NOT NULL)
    SELECT s.id INTO par FROM up JOIN game_classes s ON s.plan_id = up.id AND s.slot = r.slot ORDER BY up.k LIMIT 1;
    INSERT INTO game_classes (kind, code, title, note, formation_code, plan_id, slot, number, parent_id, sort_order)
    VALUES ('slot', r.plan_code || '_' || coalesce(r.number, r.slot), r.plan_title || ' · ' || coalesce(r.number, r.slot),
            r.label || coalesce(' — ' || r.slot_role, ''), r.formation_code, r.plan_id, r.slot, r.number, par, r.slot);
  END LOOP;
END $$;

-- 3. move the members: a key that names several slots ('CB', 'CM') goes to each of them
INSERT INTO game_class_vars (class_id, position, var, value, note, against, source)
SELECT DISTINCT ON (s.id, v.var, v.against) s.id, '', v.var, v.value, v.note, v.against, v.source
  FROM game_class_vars v JOIN bs b ON b.plan_id = v.class_id AND (v.position = b.label OR v.position = b.label || '#' || b.slot)
  JOIN game_classes s ON s.plan_id = b.plan_id AND s.slot = b.slot
 WHERE v.position <> ''
 ORDER BY s.id, v.var, v.against, (v.position = b.label || '#' || b.slot) DESC;     -- 'CM#7' beats 'CM'
INSERT INTO game_class_methods (class_id, position, method, machine_code, state_code, concept_id, how)
SELECT DISTINCT ON (s.id, m.method) s.id, '', m.method, m.machine_code, m.state_code, m.concept_id, m.how
  FROM game_class_methods m JOIN bs b ON b.plan_id = m.class_id AND (m.position = b.label OR m.position = b.label || '#' || b.slot)
  JOIN game_classes s ON s.plan_id = b.plan_id AND s.slot = b.slot
 WHERE m.position <> ''
 ORDER BY s.id, m.method, (m.position = b.label || '#' || b.slot) DESC;
DELETE FROM game_class_vars v USING game_classes c WHERE c.id = v.class_id AND c.kind = 'plan' AND v.position <> '';
DELETE FROM game_class_methods m USING game_classes c WHERE c.id = m.class_id AND c.kind = 'plan' AND m.position <> '';

-- 4. derived direct opponents now land on the root plans' slot classes
CREATE OR REPLACE FUNCTION game_refresh_direct_opponents() RETURNS void LANGUAGE sql AS $$
  DELETE FROM game_class_vars WHERE source = 'derived' AND var IN ('direct_opponent', 'free_men');
  WITH plan AS (SELECT c.id, f.positions_json AS board FROM game_classes c JOIN formations f ON f.code = c.formation_code
                 WHERE c.kind = 'plan' AND c.parent_id IS NULL),
  ours0 AS (SELECT p.id AS plan_id, (s->>'slot')::int AS slot, (s->>'x')::float8 AS x, (s->>'y')::float8 AS y
             FROM plan p, jsonb_array_elements(p.board) s WHERE s->>'label' <> 'GK'),
  -- depth as a share of each team's own spread (0 = its back line, 1 = its front line): line faces line
  ours AS (SELECT *, (y - min(y) OVER w) / nullif(max(y) OVER w - min(y) OVER w, 0) AS d FROM ours0 WINDOW w AS (PARTITION BY plan_id)),
  theirs0 AS (SELECT f.code AS against, (s->>'slot')::int AS slot, s->>'label' AS label,
                    100 - (s->>'x')::float8 AS x, 100 - (s->>'y')::float8 AS y,           -- their board turned round into our frame
                    count(*) OVER (PARTITION BY f.code, s->>'label') AS n
               FROM formations f, jsonb_array_elements(f.positions_json) s WHERE s->>'label' <> 'GK'),
  theirs AS (SELECT *, (y - min(y) OVER w) / nullif(max(y) OVER w - min(y) OVER w, 0) AS d FROM theirs0 WINDOW w AS (PARTITION BY against)),
  pick AS (SELECT DISTINCT ON (o.plan_id, o.slot, t.against) o.plan_id, o.slot, t.against,
                  t.label AS t_label, t.slot AS t_slot, t.n AS t_n,
                  sqrt(((o.x - t.x) * 0.68) ^ 2 + ((o.y - t.y) * 1.05) ^ 2) AS m       -- board % → metres on 105 × 68
             FROM ours o CROSS JOIN theirs t
            -- who is opposite = same lane (width in metres) on the facing line (depth share × 40 m), not raw board distance
            ORDER BY o.plan_id, o.slot, t.against, sqrt(((o.x - t.x) * 0.68) ^ 2 + ((coalesce(o.d, 0.5) - coalesce(t.d, 0.5)) * 40) ^ 2), t.slot)
  INSERT INTO game_class_vars (class_id, position, var, value, note, against, source)
  SELECT s.id, '', 'direct_opponent',
         jsonb_build_object('their', CASE WHEN k.t_n > 1 THEN k.t_label || '·' || k.t_slot ELSE k.t_label END, 'm', round(k.m::numeric, 1)),
         'stands opposite him on the boards', k.against, 'derived'
    FROM pick k JOIN game_classes s ON s.plan_id = k.plan_id AND s.slot = k.slot
  UNION ALL
  SELECT p.id, '', 'free_men',
         jsonb_build_object('their', coalesce((SELECT jsonb_agg(CASE WHEN t.n > 1 THEN t.label || '·' || t.slot ELSE t.label END ORDER BY t.slot)
                                                 FROM theirs t WHERE t.against = f.code
                                                  AND NOT EXISTS (SELECT 1 FROM pick k WHERE k.plan_id = p.id AND k.against = f.code AND k.t_slot = t.slot)), '[]'::jsonb)),
         'nobody stands opposite them', f.code, 'derived'
    FROM plan p CROSS JOIN formations f;
$$;
SELECT game_refresh_direct_opponents();

-- 5. a man's slot cards: the plan chain's team-wide methods + his slot class chain (nearest slot class up the plans)
CREATE OR REPLACE FUNCTION game_plan_slot_cards(p_plan integer, p_pos text, p_slot integer)
RETURNS TABLE(method text, concept_id smallint) LANGUAGE sql STABLE AS $$
  WITH RECURSIVE pch AS (SELECT id, parent_id, 0 AS depth FROM game_classes WHERE id = p_plan
                         UNION ALL SELECT c.id, c.parent_id, pch.depth + 1 FROM pch JOIN game_classes c ON c.id = pch.parent_id),
  sc AS (SELECT s.id FROM pch JOIN game_classes s ON s.plan_id = pch.id AND s.slot = p_slot ORDER BY pch.depth LIMIT 1),
  sch AS (SELECT id, parent_id FROM game_classes WHERE id = (SELECT id FROM sc)
          UNION ALL SELECT c.id, c.parent_id FROM sch JOIN game_classes c ON c.id = sch.parent_id),
  cand AS (SELECT m.method, m.concept_id, pch.depth, 0 AS rk FROM sch JOIN game_classes s ON s.id = sch.id
             JOIN pch ON pch.id = s.plan_id JOIN game_class_methods m ON m.class_id = s.id
           UNION ALL
           SELECT m.method, m.concept_id, pch.depth, 1 FROM pch JOIN game_class_methods m ON m.class_id = pch.id AND m.position = '')
  SELECT DISTINCT ON (method) method, concept_id FROM cand ORDER BY method, depth, rk
$$;
SELECT game_refresh_player_knows();

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: slots heading', 'taxonomy', 'cls_slots', 'Positions — one class per number', 909, true, false),
 ('Football', 'Taxonomy — classes: slot uses parent', 'taxonomy', 'cls_uses', 'uses {cls}', 910, true, false);
COMMIT;
