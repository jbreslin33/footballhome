-- 5083: every class variable can be set AGAINST one formation (owner 11/28: "its diff for diff formations we face
-- right? like look at the tactic books they always have diff defense depending on opponent formation" · "we need
-- to not be afraid of more data etc. we are modeling football a complex system").
--   game_class_vars.against = a formations.code ('' = any formation); source = 'coach' (written) | 'derived' (computed).
--   Resolution (page now, engine in pass 2): walk the class chain from the root; in each class its '' rows, then its
--   rows against the formation we face. So a child's coach call beats the parent's derived answer (Klopp's 9 → their 6).
--   game_refresh_direct_opponents(): for every root plan × EVERY formation in the catalogue × every outfield slot,
--   the man who stands opposite him (nearest on their board turned round), how far apart, and who of theirs nobody
--   has ("free men"). Dense on purpose: 3 plans × 25 formations × 10 slots.
BEGIN;
ALTER TABLE game_class_vars ADD COLUMN against text NOT NULL DEFAULT '',
                            ADD COLUMN source  text NOT NULL DEFAULT 'coach' CHECK (source IN ('coach', 'derived'));
ALTER TABLE game_class_vars DROP CONSTRAINT game_class_vars_pkey;
ALTER TABLE game_class_vars ADD PRIMARY KEY (class_id, position, var, against);

CREATE OR REPLACE FUNCTION game_refresh_direct_opponents() RETURNS void LANGUAGE sql AS $$
  DELETE FROM game_class_vars WHERE source = 'derived' AND var IN ('direct_opponent', 'free_men');
  WITH plan AS (SELECT c.id, f.positions_json AS board FROM game_classes c JOIN formations f ON f.code = c.formation_code
                 WHERE c.kind = 'plan' AND c.parent_id IS NULL),
  ours0 AS (SELECT p.id AS class_id, (s->>'slot')::int AS slot, s->>'label' AS label, (s->>'x')::float8 AS x, (s->>'y')::float8 AS y,
                  count(*) OVER (PARTITION BY p.id, s->>'label') AS n
             FROM plan p, jsonb_array_elements(p.board) s WHERE s->>'label' <> 'GK'),
  -- depth as a share of each team's own spread (0 = its back line, 1 = its front line): line faces line
  ours AS (SELECT *, (y - min(y) OVER w) / nullif(max(y) OVER w - min(y) OVER w, 0) AS d FROM ours0 WINDOW w AS (PARTITION BY class_id)),
  theirs0 AS (SELECT f.code AS against, (s->>'slot')::int AS slot, s->>'label' AS label,
                    100 - (s->>'x')::float8 AS x, 100 - (s->>'y')::float8 AS y,           -- their board turned round into our frame
                    count(*) OVER (PARTITION BY f.code, s->>'label') AS n
               FROM formations f, jsonb_array_elements(f.positions_json) s WHERE s->>'label' <> 'GK'),
  theirs AS (SELECT *, (y - min(y) OVER w) / nullif(max(y) OVER w - min(y) OVER w, 0) AS d FROM theirs0 WINDOW w AS (PARTITION BY against)),
  pick AS (SELECT DISTINCT ON (o.class_id, o.slot, t.against) o.class_id, o.slot, o.label, o.n, t.against,
                  t.label AS t_label, t.slot AS t_slot, t.n AS t_n,
                  sqrt(((o.x - t.x) * 0.68) ^ 2 + ((o.y - t.y) * 1.05) ^ 2) AS m       -- board % → metres on 105 × 68
             FROM ours o CROSS JOIN theirs t
            -- who is opposite = same lane (width in metres) on the facing line (depth share × 40 m), not raw board distance:
            -- the boards are kickoff shapes, so raw distance hands our winger their 6 instead of their full-back
            ORDER BY o.class_id, o.slot, t.against, sqrt(((o.x - t.x) * 0.68) ^ 2 + ((coalesce(o.d, 0.5) - coalesce(t.d, 0.5)) * 40) ^ 2), t.slot)
  INSERT INTO game_class_vars (class_id, position, var, value, note, against, source)
  SELECT class_id, CASE WHEN n > 1 THEN label || '#' || slot ELSE label END, 'direct_opponent',
         jsonb_build_object('their', CASE WHEN t_n > 1 THEN t_label || '·' || t_slot ELSE t_label END, 'm', round(m::numeric, 1)),
         'stands opposite him on the boards', against, 'derived'
    FROM pick
  UNION ALL
  SELECT p.id, '', 'free_men',
         jsonb_build_object('their', coalesce((SELECT jsonb_agg(CASE WHEN t.n > 1 THEN t.label || '·' || t.slot ELSE t.label END ORDER BY t.slot)
                                                 FROM theirs t WHERE t.against = f.code
                                                  AND NOT EXISTS (SELECT 1 FROM pick k WHERE k.class_id = p.id AND k.against = f.code AND k.t_slot = t.slot)), '[]'::jsonb)),
         'nobody stands opposite them', f.code, 'derived'
    FROM plan p CROSS JOIN formations f;
$$;
SELECT game_refresh_direct_opponents();

INSERT INTO game_class_member_types (kind, name, type, doc, unit) VALUES
 ('var', 'free_men', 'TheirSlot[]', 'their men nobody stands opposite — who the plan has to hand to someone', '')
ON CONFLICT (kind, name) DO NOTHING;

-- Klopp against a double pivot: there are two 6s, so his 9 takes one and the 8 on the other side jumps the other
INSERT INTO game_class_vars (class_id, position, var, value, note, against)
SELECT id, 'ST', 'direct_opponent', '"their CDM·6"', 'two 6s: the 9 screens one, the far 8 jumps the other', '4-2-3-1'
  FROM game_classes WHERE code = 'klopp433';

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: against pills', 'taxonomy', 'cls_vs', 'Against', 905, true, false),
 ('Football', 'Taxonomy — classes: against any', 'taxonomy', 'cls_vs_any', 'any formation', 906, true, false),
 ('Football', 'Taxonomy — classes: against note', 'taxonomy', 'cls_vs_note', 'Pick the formation we face: plans show what they do against it (computed lines are faded with "derived"; the coach''s calls win).', 907, true, false),
 ('Football', 'Taxonomy — classes: metres apart', 'taxonomy', 'cls_m_apart', '≈{m} m apart', 908, true, false);
COMMIT;
