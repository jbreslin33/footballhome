-- 5073 (2026-11-28): EVERY player points to EVERY role (owner 11/28: "lets not take short cuts. why is it bad to just keep it
-- simple and have pointers to all roles?" — it isn't: 396 × the roles is tiny). Each pointer says where its number comes from:
--   curated      someone who knows set it (Kanté, ball-winner, 95) — never overwritten
--   experienced  his listed position's role — his attribute fit to the role's demands
--   derived      any other role — his fit, less an inexperience penalty (× 0.7)
-- A role's DEMANDS are class vars 'demand:<attribute>' (weight 1-3), inherited down the role tree (a child replaces a weight).
-- game_refresh_player_roles() recomputes experienced + derived; triggers keep them current when attributes or demands change.
BEGIN;
-- three attributes the roles need
INSERT INTO game_class_vars (class_id, position, var, value)
SELECT c.id, '', v.a, to_jsonb(v.r) FROM game_classes c JOIN (VALUES
  ('p_player', 'heading', 50), ('p_player', 'strength', 55), ('p_player', 'goalkeeping', 10),
  ('p_gk', 'goalkeeping', 75), ('p_cb', 'heading', 72), ('p_cb', 'strength', 72), ('p_striker', 'heading', 60), ('p_striker', 'strength', 62),
  ('p_pivot', 'strength', 62), ('p_vardy', 'heading', 58), ('p_okazaki', 'heading', 66), ('p_firmino', 'first_touch', 85),
  ('p_firmino', 'passing', 78), ('p_firmino', 'dribbling', 80), ('p_firmino', 'reading', 82), ('p_coutinho', 'passing', 82), ('p_coutinho', 'finishing', 75),
  ('p_mahrez', 'finishing', 74), ('p_mahrez', 'passing', 76), ('p_kante', 'passing', 72), ('p_kante', 'positioning', 80), ('p_kante', 'marking', 74)) v(code, a, r)
  ON c.code = v.code
ON CONFLICT (class_id, position, var) DO UPDATE SET value = EXCLUDED.value;

-- each role's demands (weight 1-3); a child only states what it changes
INSERT INTO game_class_vars (class_id, position, var, value)
SELECT c.id, '', 'demand:' || d.a, to_jsonb(d.w) FROM game_classes c JOIN (VALUES
 ('r_forward','finishing',1),('r_forward','pace',1),('r_forward','dribbling',1),
 ('r_gk','goalkeeping',3),('r_gk','positioning',2),('r_gk','reading',1),
 ('r_sweeper_keeper','pace',1),('r_sweeper_keeper','passing',1),
 ('r_cb','marking',3),('r_cb','positioning',3),('r_cb','heading',2),('r_cb','strength',2),('r_cb','reading',1),
 ('r_bpcb','passing',2),('r_bpcb','first_touch',1),('r_stopper','pace',1),('r_stopper','pressing',1),
 ('r_libero','reading',2),('r_libero','passing',1),('r_no_nonsense_cb','heading',3),('r_wide_cb','pace',1),
 ('r_fb','pace',2),('r_fb','stamina',2),('r_fb','marking',2),('r_fb','positioning',1),('r_fb','passing',1),
 ('r_wing_back','stamina',3),('r_wing_back','pace',3),('r_wing_back','dribbling',1),
 ('r_inverted_fb','passing',2),('r_inverted_fb','positioning',2),('r_complete_wing_back','dribbling',2),('r_complete_wing_back','passing',2),
 ('r_inverted_wing_back','passing',2),('r_no_nonsense_fb','marking',3),
 ('r_pivot','positioning',3),('r_pivot','reading',3),('r_pivot','passing',2),('r_pivot','marking',1),
 ('r_anchor','marking',2),('r_regista','passing',3),('r_regista','first_touch',2),('r_half_back','marking',2),
 ('r_segundo_volante','stamina',2),('r_segundo_volante','finishing',1),('r_dm_ball_winner','pressing',3),
 ('r_cm','passing',2),('r_cm','stamina',2),('r_cm','first_touch',1),('r_cm','pressing',1),('r_cm','reading',1),
 ('r_ball_winner','pressing',3),('r_ball_winner','reading',3),('r_box_to_box','stamina',3),('r_box_to_box','pace',1),('r_box_to_box','finishing',1),
 ('r_mezzala','dribbling',2),('r_mezzala','first_touch',2),('r_carrilero','stamina',3),('r_carrilero','positioning',2),
 ('r_advanced_playmaker_cm','passing',3),('r_advanced_playmaker_cm','first_touch',2),('r_roaming_playmaker','passing',2),
 ('r_am','passing',3),('r_am','first_touch',2),('r_am','dribbling',2),('r_am','reading',1),
 ('r_the10','reading',2),('r_trequartista','first_touch',3),('r_enganche','first_touch',3),('r_advanced_playmaker_am','dribbling',1),
 ('r_shadow_striker','finishing',2),('r_shadow_striker','reading',2),
 ('r_winger','pace',3),('r_winger','acceleration',2),('r_winger','dribbling',2),('r_winger','stamina',1),
 ('r_inverted_winger','dribbling',3),('r_inverted_winger','finishing',1),('r_inside_forward','finishing',2),('r_inside_forward','acceleration',2),
 ('r_wide_playmaker','passing',3),('r_wide_playmaker','first_touch',2),('r_wide_mid','stamina',2),('r_wide_mid','marking',1),
 ('r_defensive_winger','marking',2),('r_defensive_winger','stamina',2),('r_raumdeuter','reading',3),('r_raumdeuter','finishing',2),
 ('r_wide_target_man','heading',3),('r_wide_target_man','strength',2),
 ('r_striker','finishing',3),('r_striker','positioning',2),('r_striker','first_touch',1),('r_striker','pace',1),
 ('r_the9','strength',1),('r_false9','passing',2),('r_false9','first_touch',3),('r_false9','dribbling',2),('r_false9','reading',2),('r_false9','finishing',1),
 ('r_target_man','heading',3),('r_target_man','strength',3),('r_poacher','positioning',3),('r_poacher','acceleration',2),
 ('r_pressing_forward','pressing',3),('r_pressing_forward','stamina',3),('r_advanced_forward','pace',3),('r_advanced_forward','acceleration',2),
 ('r_deep_lying_forward','first_touch',3),('r_deep_lying_forward','passing',2),('r_deep_lying_forward','strength',2),
 ('r_complete_forward','passing',2),('r_complete_forward','strength',2),('r_complete_forward','dribbling',2),
 ('r_second_striker','finishing',2),
 ('r_trequartista_fwd','first_touch',3),('r_trequartista_fwd','dribbling',3)) d(code, a, w) ON c.code = d.code
ON CONFLICT (class_id, position, var) DO UPDATE SET value = EXCLUDED.value;
INSERT INTO game_class_vars (class_id, position, var, value) SELECT id, '', 'demand:passing', '2' FROM game_classes WHERE code = 'r_second_striker'
ON CONFLICT (class_id, position, var) DO UPDATE SET value = EXCLUDED.value;

-- the dense table: every player × every role, each with its source
ALTER TABLE game_demo_player_roles ADD COLUMN source text NOT NULL DEFAULT 'curated' CHECK (source IN ('curated', 'experienced', 'derived'));
UPDATE game_demo_player_roles r SET source = 'experienced'
  FROM game_demo_players p, game_classes c
 WHERE p.team_id = r.team_id AND p.shirt = r.shirt AND c.id = r.role_class_id AND r.proficiency = 80
   AND c.code = CASE p.position WHEN 'GK' THEN 'r_gk' WHEN 'CB' THEN 'r_cb' WHEN 'RB' THEN 'r_fb' WHEN 'LB' THEN 'r_fb' WHEN 'CDM' THEN 'r_pivot'
                WHEN 'CM' THEN 'r_cm' WHEN 'CAM' THEN 'r_am' WHEN 'RW' THEN 'r_winger' WHEN 'LW' THEN 'r_winger' WHEN 'RM' THEN 'r_winger'
                WHEN 'LM' THEN 'r_winger' WHEN 'ST' THEN 'r_striker' END;

CREATE OR REPLACE FUNCTION game_refresh_player_roles() RETURNS void LANGUAGE sql AS $$
  WITH RECURSIVE pc AS (
      SELECT p.team_id, p.shirt, p.player_class_id AS cid, 0 AS depth FROM game_demo_players p WHERE p.player_class_id IS NOT NULL
      UNION ALL
      SELECT pc.team_id, pc.shirt, c.parent_id, pc.depth + 1 FROM pc JOIN game_classes c ON c.id = pc.cid WHERE c.parent_id IS NOT NULL),
    attrs AS (
      SELECT DISTINCT ON (pc.team_id, pc.shirt, v.var) pc.team_id, pc.shirt, v.var AS attr, (v.value #>> '{}')::numeric AS val
        FROM pc JOIN game_class_vars v ON v.class_id = pc.cid AND v.position = ''
       WHERE v.var IN ('pace','acceleration','stamina','positioning','pressing','marking','passing','first_touch','dribbling','finishing','reading','heading','strength','goalkeeping')
       ORDER BY pc.team_id, pc.shirt, v.var, pc.depth),
    rc AS (
      SELECT id AS rid, id AS cid, 0 AS depth FROM game_classes WHERE kind = 'role'
      UNION ALL
      SELECT rc.rid, c.parent_id, rc.depth + 1 FROM rc JOIN game_classes c ON c.id = rc.cid WHERE c.parent_id IS NOT NULL),
    dem AS (
      SELECT DISTINCT ON (rc.rid, v.var) rc.rid, substr(v.var, 8) AS attr, (v.value #>> '{}')::numeric AS w
        FROM rc JOIN game_class_vars v ON v.class_id = rc.cid AND v.position = '' AND v.var LIKE 'demand:%'
       ORDER BY rc.rid, v.var, rc.depth),
    fit AS (
      SELECT a.team_id, a.shirt, d.rid, round(sum(d.w * a.val) / nullif(sum(d.w), 0))::int AS f
        FROM dem d JOIN attrs a ON a.attr = d.attr WHERE d.w > 0 GROUP BY a.team_id, a.shirt, d.rid)
  INSERT INTO game_demo_player_roles (team_id, shirt, role_class_id, proficiency, source)
  SELECT f.team_id, f.shirt, f.rid, LEAST(100, GREATEST(0, CASE WHEN e.source = 'experienced' THEN f.f ELSE round(f.f * 0.7) END)),
         COALESCE(e.source, 'derived')
    FROM fit f LEFT JOIN game_demo_player_roles e ON e.team_id = f.team_id AND e.shirt = f.shirt AND e.role_class_id = f.rid
  ON CONFLICT (team_id, shirt, role_class_id) DO UPDATE SET proficiency = EXCLUDED.proficiency
   WHERE game_demo_player_roles.source <> 'curated';
$$;
CREATE OR REPLACE FUNCTION game_refresh_player_roles_trg() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN PERFORM game_refresh_player_roles(); RETURN NULL; END $$;
CREATE TRIGGER game_class_vars_refresh_roles AFTER INSERT OR UPDATE OR DELETE ON game_class_vars
  FOR EACH STATEMENT EXECUTE FUNCTION game_refresh_player_roles_trg();
CREATE TRIGGER game_demo_players_refresh_roles AFTER UPDATE OF player_class_id ON game_demo_players
  FOR EACH STATEMENT EXECUTE FUNCTION game_refresh_player_roles_trg();
SELECT game_refresh_player_roles();
COMMIT;
