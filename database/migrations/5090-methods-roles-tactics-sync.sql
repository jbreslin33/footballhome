-- 5090: fill and sync so the whole thing can be evaluated (owner 11/28: "lets do those and sync so we can fully
-- evaluate and decide what to fix").
--   1. every generic position names its role (was only wingers / 9s)
--   2. methods carry WHO they act on (game_class_methods.their_numbers, their shirt numbers) so three of them drive
--      the engine: pressTrigger (their man receiving sends this man), angle (the presser hides that man), marking (his man)
--   3. game_team_plan returns them (+ the plan's board, so a team on another shape keeps its own spots)
--   4. the 🎯 Tactics pill's plans (tactic_plans → states → jobs) ARE plan classes: game_refresh_tactic_classes()
--      writes one plan class per tactic plan, a position class per slot and a method per state ("when their 4 has
--      it: cover-shadow their 5"); triggers keep it in step with every edit in Game Center. Lighthouse plays its
--      3-5-2 (3-R2) high-block plan.
BEGIN;
-- 1
UPDATE game_class_vars SET value = to_jsonb(v.role::text) FROM (VALUES
  ('g433_6', 'r_pivot'), ('g4231_9', 'r_striker'), ('g4231_7', 'r_winger'), ('g4231_11', 'r_winger')) v(code, role), game_classes c
 WHERE c.code = v.code AND game_class_vars.class_id = c.id AND game_class_vars.var = 'role';
INSERT INTO game_class_vars (class_id, position, var, value, note)
SELECT c.id, '', 'role', to_jsonb(v.role::text), '' FROM (VALUES
  ('g433_1', 'r_gk'), ('g433_2', 'r_fb'), ('g433_3', 'r_fb'), ('g433_4', 'r_cb'), ('g433_5', 'r_cb'),
  ('g433_6', 'r_pivot'), ('g433_8', 'r_box_to_box'), ('g433_10', 'r_mezzala'),
  ('g442_1', 'r_gk'), ('g442_2', 'r_fb'), ('g442_3', 'r_fb'), ('g442_4', 'r_cb'), ('g442_5', 'r_cb'),
  ('g442_6', 'r_pivot'), ('g442_8', 'r_box_to_box'), ('g442_7', 'r_wide_mid'), ('g442_11', 'r_wide_mid'),
  ('g4231_1', 'r_gk'), ('g4231_2', 'r_fb'), ('g4231_3', 'r_fb'), ('g4231_4', 'r_cb'), ('g4231_5', 'r_cb'),
  ('g4231_7', 'r_winger'), ('g4231_11', 'r_winger'), ('g4231_9', 'r_striker')) v(code, role)
  JOIN game_classes c ON c.code = v.code
ON CONFLICT (class_id, position, var, against) DO NOTHING;

-- 2
ALTER TABLE game_class_methods ADD COLUMN their_numbers smallint[];
UPDATE game_class_methods m SET their_numbers = v.n::smallint[] FROM (VALUES
  ('g433_7', 'press_trigger', '{2,3}'), ('g433_11', 'press_trigger', '{2,3}'),
  ('klopp433_7', 'press_trigger', '{4,5}'), ('klopp433_11', 'press_trigger', '{4,5}'),
  ('ranieri442_7', 'press_trigger', '{2,3}'), ('ranieri442_11', 'press_trigger', '{2,3}'),
  ('klopp433_7', 'angle', '{2,3}'), ('klopp433_11', 'angle', '{2,3}'),
  ('klopp_false_9', 'angle', '{6}'), ('klopp_running_9', 'angle', '{4,5}'),
  ('g433_6', 'marking', '{10}'), ('g433_8', 'marking', '{8,10}'), ('g433_10', 'marking', '{8,10}'),
  ('g4231_10', 'marking', '{6}'), ('klopp_false_9', 'marking', '{6}')) v(code, method, n), game_classes c
 WHERE c.code = v.code AND m.class_id = c.id AND m.method = v.method;

-- the nearest class up a chain that has the method
CREATE OR REPLACE FUNCTION game_class_method_their(p_class integer, p_method text) RETURNS smallint[] LANGUAGE sql STABLE AS $$
  WITH RECURSIVE ch AS (SELECT id, parent_id, 0 AS d FROM game_classes WHERE id = p_class
                        UNION ALL SELECT c.id, c.parent_id, ch.d + 1 FROM ch JOIN game_classes c ON c.id = ch.parent_id)
  SELECT m.their_numbers FROM ch JOIN game_class_methods m ON m.class_id = ch.id AND m.method = p_method AND m.position = ''
   WHERE m.their_numbers IS NOT NULL ORDER BY ch.d LIMIT 1
$$;

-- 3
DROP FUNCTION game_team_plan(text, text);
CREATE FUNCTION game_team_plan(p_team text, p_against text)
RETURNS TABLE(ord integer, shirt integer, name text, plan text, slot_class text, variant text, role text,
              spot_x integer, spot_y integer, their_number integer, their_man text,
              engage_m numeric, defensive_line_m numeric, line_shift_m numeric,
              board text, coach boolean, man_numbers smallint[], trigger_numbers smallint[], shadow_numbers smallint[])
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
            FROM game_demo_players p, team WHERE p.team_id = team.tid AND p.lineup_slot IS NOT NULL),
  r AS (SELECT m.*, game_class_var(m.sc, 'direct_opponent', p_against) AS dop, game_class_method_their(m.sc, 'marking') AS mk FROM men m)
  SELECT r.o, r.shirt, r.name, pl.title, s.title, nullif(s.variant, ''),
         (SELECT title FROM game_classes WHERE code = game_class_var(r.sc, 'role', p_against) #>> '{}'),
         (game_class_var(r.sc, 'spot', p_against) ->> 'x')::int, (game_class_var(r.sc, 'spot', p_against) ->> 'y')::int,
         game_their_number(r.dop, p_against),
         coalesce(r.dop ->> 'their', r.dop #>> '{}'),
         (SELECT (v.value ->> 'm')::numeric FROM game_classes pc JOIN game_class_vars v ON v.class_id = pc.id
           WHERE pc.code = team.loe ->> 'ref' AND v.var = team.loe ->> 'var'),
         team.dl, team.dl_root - team.dl,
         pl.formation_code,
         -- a coach's man: his marking method's men, else a WRITTEN directOpponent (a string; a computed one is an object)
         (r.mk IS NOT NULL OR jsonb_typeof(r.dop) = 'string'),
         coalesce(r.mk, CASE WHEN jsonb_typeof(r.dop) = 'string' THEN ARRAY[game_their_number(r.dop, p_against)]::smallint[] END),
         game_class_method_their(r.sc, 'press_trigger'),
         game_class_method_their(r.sc, 'angle')
    FROM r, team JOIN game_classes pl ON pl.id = team.plan JOIN game_classes s ON true
   WHERE s.id = r.sc ORDER BY r.o
$$;

-- a computed direct opponent never overwrites a coach's (the Tactics pill's marks are coach rows)
DO $$
DECLARE src text;
BEGIN
  src := pg_get_functiondef('game_refresh_direct_opponents'::regproc);
  IF position('CROSS JOIN formations f;' IN src) = 0 THEN RAISE EXCEPTION 'direct opponents insert not found'; END IF;
  EXECUTE replace(src, 'CROSS JOIN formations f;', 'CROSS JOIN formations f ON CONFLICT (class_id, position, var, against) DO NOTHING;');
END $$;

-- the class refresh trigger skips while a bulk writer runs (it refreshes once at its end): fh.bulk_classes = on
CREATE OR REPLACE FUNCTION game_refresh_player_roles_trg() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF coalesce(current_setting('fh.bulk_classes', true), '') = 'on' THEN RETURN NULL; END IF;
  PERFORM game_refresh_player_roles(); PERFORM game_refresh_player_knows(); RETURN NULL;
END $$;

-- 4  the Tactics pill → plan classes
INSERT INTO game_class_member_types (kind, name, type, params, doc) VALUES
 ('method', 'when:', 'Job', 'Ball b', 'his job while their man with that number has the ball (🎯 Tactics pill)')
ON CONFLICT (kind, name) DO NOTHING;
CREATE OR REPLACE FUNCTION game_refresh_tactic_classes() RETURNS void LANGUAGE plpgsql AS $$
DECLARE tp record; pid integer;
BEGIN
  PERFORM set_config('fh.bulk_classes', 'on', true);
  FOR tp IN SELECT p.id, f.code AS us, o.code AS them, p.block_height AS blk, b.label AS blk_label
              FROM tactic_plans p JOIN formations f ON f.id = p.formation_id JOIN formations o ON o.id = p.opponent_formation_id
              JOIN tactic_block_heights b ON b.code = p.block_height
             WHERE p.moment = 'out_of_possession'
  LOOP
    INSERT INTO game_classes (kind, code, title, note, formation_code, sort_order)
    VALUES ('plan', 'tp' || tp.id, '🎯 ' || tp.us || ' vs ' || tp.them || ' · ' || tp.blk_label,
            'From the 🎯 Tactics pill (Game Center): each position''s job for every one of theirs on the ball. Edit it there.', tp.us, 100 + tp.id)
    ON CONFLICT (code) DO UPDATE SET title = EXCLUDED.title, formation_code = EXCLUDED.formation_code
    RETURNING id INTO pid;
    DELETE FROM game_class_vars WHERE class_id = pid;
    DELETE FROM game_class_methods WHERE class_id = pid;
    INSERT INTO game_class_vars (class_id, position, var, value, note) VALUES
      (pid, '', 'oop_shape', to_jsonb(tp.us), ''),
      (pid, '', 'line_of_engagement', jsonb_build_object('ref', 'pitch', 'var',
          CASE tp.blk WHEN 'high' THEN 'their_box' WHEN 'low' THEN 'our_third' ELSE 'halfway_line' END), tp.blk_label);
    -- its numbered positions
    INSERT INTO game_classes (kind, code, title, note, formation_code, plan_id, slot, number, sort_order)
    SELECT 'slot', 'tp' || tp.id || '_' || coalesce(r.number, (s->>'slot')::int), '🎯 ' || tp.us || ' vs ' || tp.them || ' · ' || coalesce(r.number, (s->>'slot')::int),
           s->>'label', tp.us, pid, (s->>'slot')::int, r.number, (s->>'slot')::int
      FROM formations f, jsonb_array_elements(f.positions_json) s
      LEFT JOIN formation_slot_roles r ON r.formation_code = tp.us AND r.slot = (s->>'slot')::int
     WHERE f.code = tp.us
    ON CONFLICT (plan_id, slot, variant) WHERE plan_id IS NOT NULL DO UPDATE SET title = EXCLUDED.title;
    DELETE FROM game_class_vars v USING game_classes s WHERE s.id = v.class_id AND s.plan_id = pid AND v.source = 'coach';
    DELETE FROM game_class_methods m USING game_classes s WHERE s.id = m.class_id AND s.plan_id = pid;
    -- a method per state: "when their N has it"
    INSERT INTO game_class_methods (class_id, position, method, concept_id, how, their_numbers)
    SELECT s.id, '', 'when:' || st.ball_with, k.concept_id,
           k.label || coalesce(' ' || (SELECT string_agg('their ' || t.number, ', ' ORDER BY t.ord) FROM tactic_job_targets t
                                       WHERE t.state_id = j.state_id AND t.position_id = j.position_id), ''),
           (SELECT array_agg(t.number ORDER BY t.ord) FROM tactic_job_targets t WHERE t.state_id = j.state_id AND t.position_id = j.position_id)
      FROM tactic_states st JOIN tactic_jobs j ON j.state_id = st.id JOIN tactic_job_kinds k ON k.code = j.kind
      JOIN game_classes s ON s.plan_id = pid AND s.slot = j.position_id AND s.variant = ''
     WHERE st.plan_id = tp.id
    ON CONFLICT (class_id, position, method) DO NOTHING;
    -- the settled state (their keeper on it, the root) is his standing job: whom he marks, whom he hides
    INSERT INTO game_class_methods (class_id, position, method, concept_id, how, their_numbers)
    SELECT s.id, '', CASE WHEN j.kind = 'mark' THEN 'marking' ELSE 'angle' END, k.concept_id,
           k.label || ' ' || string_agg('their ' || t.number, ', ' ORDER BY t.ord), array_agg(t.number ORDER BY t.ord)
      FROM tactic_states st JOIN tactic_jobs j ON j.state_id = st.id JOIN tactic_job_kinds k ON k.code = j.kind
      JOIN tactic_job_targets t ON t.state_id = j.state_id AND t.position_id = j.position_id
      JOIN game_classes s ON s.plan_id = pid AND s.slot = j.position_id AND s.variant = ''
     WHERE st.plan_id = tp.id AND st.parent_state_id IS NULL AND j.kind IN ('mark', 'cover_shadow', 'deter')
     GROUP BY s.id, j.kind, k.concept_id, k.label
    ON CONFLICT (class_id, position, method) DO NOTHING;
    INSERT INTO game_class_vars (class_id, position, var, value, note, against)
    SELECT s.id, '', 'direct_opponent', to_jsonb('their ' || min(t.number)), 'the 🎯 Tactics pill: he marks him', tp.them
      FROM tactic_states st JOIN tactic_jobs j ON j.state_id = st.id
      JOIN tactic_job_targets t ON t.state_id = j.state_id AND t.position_id = j.position_id
      JOIN game_classes s ON s.plan_id = pid AND s.slot = j.position_id AND s.variant = ''
     WHERE st.plan_id = tp.id AND st.parent_state_id IS NULL AND j.kind = 'mark'
     GROUP BY s.id
    ON CONFLICT (class_id, position, var, against) DO NOTHING;
  END LOOP;
  PERFORM set_config('fh.bulk_classes', 'off', true);
END $$;
SELECT game_refresh_tactic_classes();
SELECT set_config('fh.bulk_classes', 'on', true);
SELECT game_refresh_direct_opponents();
SELECT set_config('fh.bulk_classes', 'off', true);
SELECT game_refresh_player_roles();
SELECT game_refresh_player_knows();
CREATE OR REPLACE FUNCTION game_tactic_classes_trg() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  PERFORM game_refresh_tactic_classes();
  PERFORM set_config('fh.bulk_classes', 'on', true); PERFORM game_refresh_direct_opponents(); PERFORM set_config('fh.bulk_classes', 'off', true);
  PERFORM game_refresh_player_roles(); PERFORM game_refresh_player_knows(); RETURN NULL;
END $$;
CREATE TRIGGER game_tactic_classes_jobs AFTER INSERT OR UPDATE OR DELETE ON tactic_jobs FOR EACH STATEMENT EXECUTE FUNCTION game_tactic_classes_trg();
CREATE TRIGGER game_tactic_classes_targets AFTER INSERT OR UPDATE OR DELETE ON tactic_job_targets FOR EACH STATEMENT EXECUTE FUNCTION game_tactic_classes_trg();
CREATE TRIGGER game_tactic_classes_plans AFTER INSERT OR UPDATE ON tactic_plans FOR EACH STATEMENT EXECUTE FUNCTION game_tactic_classes_trg();

UPDATE game_demo_teams SET plan_class_id = (SELECT id FROM game_classes WHERE code = 'tp1') WHERE name = 'Lighthouse';

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: kind plan note tactics', 'taxonomy', 'cls_tactics_note', '🎯 = from the Tactics pill in Game Center — edit it there; it updates here.', 916, true, false);
COMMIT;
