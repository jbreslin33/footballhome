-- 5067 (2026-11-28): ROLES are their own classes; players POINT to the roles they can play (owner 11/28: "how do we handle a
-- player switching positions? he would need multiple potential roles … would each role be a class that the player can
-- have as a pointer?" · "not just traditional positions but roles right? ball winning mid? false 9 etc"). Three kinds of
-- class: PLAYER (the man: attributes, habits, knowledge), ROLE (a way to play a position: methods, with role → specialised
-- role inheritance), PLAN (the team: what each slot does, and which role it asks for). Composition, not inheritance, for
-- roles: a player HAS roles, each with a proficiency; his current role = what his slot asks for.
BEGIN;
ALTER TABLE game_classes DROP CONSTRAINT game_classes_kind_check;
ALTER TABLE game_classes ADD CONSTRAINT game_classes_kind_check CHECK (kind IN ('plan', 'player', 'role'));

-- the position archetypes become the role tree's roots; their attribute defaults stay with the PLAYER side as "Typical …"
CREATE TEMP TABLE pos(code text, role_code text, role_title text, typical text) ON COMMIT DROP;
INSERT INTO pos VALUES ('p_gk','r_gk','Goalkeeper','Typical goalkeeper'), ('p_cb','r_cb','Centre-back','Typical centre-back'),
 ('p_fb','r_fb','Full-back','Typical full-back'), ('p_pivot','r_pivot','Holding midfielder','Typical holding midfielder'),
 ('p_cm','r_cm','Central midfielder','Typical central midfielder'), ('p_am','r_am','Attacking midfielder','Typical attacking midfielder'),
 ('p_winger','r_winger','Winger','Typical winger'), ('p_striker','r_striker','Striker','Typical striker');
UPDATE game_classes c SET title = pos.typical, note = 'The attributes a typical ' || lower(pos.role_title) || ' has — every unnamed player of that position. How he PLAYS comes from his roles.'
  FROM pos WHERE c.code = pos.code;
INSERT INTO game_classes (kind, code, title, parent_id, note, sort_order)
SELECT 'role', role_code, role_title, NULL, 'The traditional position — its specialised roles extend it.', 200 + row_number() OVER () FROM pos;
-- the three specialisations built earlier become roles under their position; individuals re-point to "Typical …"
UPDATE game_classes SET kind = 'role', code = 'r_inverted_winger', parent_id = (SELECT id FROM game_classes WHERE code = 'r_winger') WHERE code = 'p_inverted_winger';
UPDATE game_classes SET kind = 'role', code = 'r_pressing_forward', parent_id = (SELECT id FROM game_classes WHERE code = 'r_striker') WHERE code = 'p_pressing_forward';
UPDATE game_classes SET kind = 'role', code = 'r_ball_winner', parent_id = (SELECT id FROM game_classes WHERE code = 'r_cm') WHERE code = 'p_ball_winner';
-- their attribute numbers belong to men, not roles: keep only methods on the roles
DELETE FROM game_class_vars WHERE class_id IN (SELECT id FROM game_classes WHERE code IN ('r_inverted_winger','r_pressing_forward','r_ball_winner'));
UPDATE game_classes SET parent_id = (SELECT id FROM game_classes WHERE code = v.p) FROM (VALUES
  ('p_vardy','p_striker'), ('p_okazaki','p_striker'), ('p_firmino','p_striker'), ('p_kante','p_cm'), ('p_mahrez','p_winger'), ('p_coutinho','p_winger')) v(c, p)
 WHERE game_classes.code = v.c;
UPDATE game_class_vars SET value = '86' WHERE var = 'pressing' AND class_id = (SELECT id FROM game_classes WHERE code = 'p_vardy');
INSERT INTO game_class_vars (class_id, position, var, value) SELECT id, '', 'pressing', '86' FROM game_classes WHERE code = 'p_vardy' ON CONFLICT DO NOTHING;
INSERT INTO game_class_vars (class_id, position, var, value) SELECT id, '', 'stamina', '88' FROM game_classes WHERE code = 'p_vardy' ON CONFLICT DO NOTHING;
INSERT INTO game_class_vars (class_id, position, var, value) SELECT id, '', 'reading', '90' FROM game_classes WHERE code = 'p_kante' ON CONFLICT DO NOTHING;
-- the roles' generic "how" lives on the role roots (moved off the player root)
UPDATE game_class_methods SET class_id = (SELECT id FROM game_classes WHERE code = 'r_striker') WHERE method = 'press' AND class_id = (SELECT id FROM game_classes WHERE code = 'p_player');

-- ── the role tree: every specialised role, with its method and card ──
CREATE FUNCTION pg_temp.role(c text, t text, parent text, n text, meth text, mc text, sc text, cid int, how text, so int) RETURNS void AS $$
  WITH r AS (INSERT INTO game_classes (kind, code, title, parent_id, note, sort_order)
             VALUES ('role', c, t, (SELECT id FROM game_classes WHERE code = parent), n, so) RETURNING id)
  INSERT INTO game_class_methods (class_id, position, method, machine_code, state_code, concept_id, how)
  SELECT id, '', meth, mc, sc, cid::smallint, how FROM r $$ LANGUAGE sql;
SELECT pg_temp.role('r_sweeper_keeper', 'Sweeper keeper', 'r_gk', 'Plays high, sweeps behind the line.', 'out_of_possession', NULL, NULL, 7, 'come off the line to sweep behind the back four', 220);
SELECT pg_temp.role('r_bpcb', 'Ball-playing centre-back', 'r_cb', 'The first playmaker from the back.', 'in_possession', NULL, NULL, 195, 'step in with the ball and break the first line', 221);
SELECT pg_temp.role('r_stopper', 'Stopper', 'r_cb', 'Steps out to meet his man.', 'out_of_possession', 'marking-steps', 'pick_up', 150, 'step out to the man between the lines', 222);
SELECT pg_temp.role('r_libero', 'Libero', 'r_cb', 'The free man at the back.', 'out_of_possession', 'engine-marking_scheme', 'free', 26, 'the spare man behind the markers', 223);
SELECT pg_temp.role('r_wing_back', 'Wing-back', 'r_fb', 'Owns the whole flank.', 'in_possession', 'support-ways', 'offer_wide', 41, 'overlap and give the width', 224);
SELECT pg_temp.role('r_inverted_fb', 'Inverted full-back', 'r_fb', 'Steps into midfield with the ball.', 'in_possession', 'ip-shape', 'build_shape', 211, 'tuck inside into midfield in build-up', 225);
SELECT pg_temp.role('r_anchor', 'Anchor', 'r_pivot', 'Sits in front of the back four.', 'out_of_possession', 'role', 'third_defender', 191, 'screen the back four, never leave the zone', 226);
SELECT pg_temp.role('r_regista', 'Deep-lying playmaker (regista)', 'r_pivot', 'Dictates from deep.', 'in_possession', 'ip-team-ways', 'circulate', 89, 'drop between the centre-backs and organise the passing', 227);
SELECT pg_temp.role('r_box_to_box', 'Box-to-box midfielder', 'r_cm', 'Both boxes, all game.', 'in_possession', 'support-ways', 'third_man', 227, 'follow the pass into the next line, then get back', 228);
SELECT pg_temp.role('r_mezzala', 'Mezzala', 'r_cm', 'The half-space runner.', 'in_possession', 'support-ways', 'move_across', 55, 'drift into the half-space and the lane the winger leaves', 229);
SELECT pg_temp.role('r_shadow_striker', 'Shadow striker', 'r_am', 'Arrives late from behind the 9.', 'in_possession', 'box-ways', 'late_arrival', 40, 'arrive late in the box', 230);
SELECT pg_temp.role('r_trequartista', 'Trequartista', 'r_am', 'Free between the lines.', 'in_possession', 'support-ways', 'show_short', 93, 'find the pocket between their lines', 231);
SELECT pg_temp.role('r_inside_forward', 'Inside forward', 'r_winger', 'Starts wide, finishes centrally.', 'in_possession', 'run-ways', 'channel', 30, 'run inside off the wing, onto the goal', 232);
SELECT pg_temp.role('r_wide_playmaker', 'Wide playmaker', 'r_winger', 'Comes inside to make the play.', 'in_possession', 'support-ways', 'show_short', 182, 'come short from the wing for the ball', 233);
SELECT pg_temp.role('r_false9', 'False 9', 'r_striker', 'Drops off the line into midfield; drags a centre-back or makes the extra man.', 'in_possession', 'support-ways', 'show_short', 181, 'drop into midfield, then send it long behind', 234);
SELECT pg_temp.role('r_target_man', 'Target man', 'r_striker', 'The reference for the long ball.', 'in_possession', NULL, NULL, 81, 'hold up the long ball for the runners', 235);
SELECT pg_temp.role('r_poacher', 'Poacher', 'r_striker', 'Lives on the last defender, finishes.', 'in_possession', 'run-ways', 'in_behind', 184, 'stay on the last defender, stay onside, finish', 236);
UPDATE game_classes SET note = 'Presses first and never stops.' WHERE code = 'r_pressing_forward';

-- ── each player POINTS to the roles he can play, with a proficiency (0-100) ──
CREATE TABLE game_demo_player_roles (
  team_id integer NOT NULL, shirt integer NOT NULL, role_class_id integer NOT NULL REFERENCES game_classes(id),
  proficiency smallint NOT NULL CHECK (proficiency BETWEEN 0 AND 100), PRIMARY KEY (team_id, shirt, role_class_id));
INSERT INTO game_demo_player_roles (team_id, shirt, role_class_id, proficiency)
SELECT p.team_id, p.shirt, (SELECT id FROM game_classes WHERE code = CASE p.position WHEN 'GK' THEN 'r_gk' WHEN 'CB' THEN 'r_cb'
         WHEN 'RB' THEN 'r_fb' WHEN 'LB' THEN 'r_fb' WHEN 'CDM' THEN 'r_pivot' WHEN 'CM' THEN 'r_cm' WHEN 'CAM' THEN 'r_am'
         WHEN 'RW' THEN 'r_winger' WHEN 'LW' THEN 'r_winger' WHEN 'RM' THEN 'r_winger' WHEN 'LM' THEN 'r_winger' WHEN 'ST' THEN 'r_striker' END), 80
  FROM game_demo_players p WHERE p.position <> 'SUB';
INSERT INTO game_demo_player_roles (team_id, shirt, role_class_id, proficiency)
SELECT p.team_id, p.shirt, (SELECT id FROM game_classes WHERE code = v.r), v.pr
  FROM game_demo_players p JOIN (VALUES
   ('Jamie Vardy', 'r_pressing_forward', 90), ('Jamie Vardy', 'r_poacher', 88),
   ('Shinji Okazaki', 'r_pressing_forward', 92), ('Shinji Okazaki', 'r_shadow_striker', 80),
   ('Roberto Firmino', 'r_false9', 90), ('Roberto Firmino', 'r_pressing_forward', 86), ('Roberto Firmino', 'r_am', 82),
   ('N''Golo Kanté', 'r_ball_winner', 95), ('N''Golo Kanté', 'r_box_to_box', 85), ('N''Golo Kanté', 'r_pivot', 82),
   ('Riyad Mahrez', 'r_inverted_winger', 92), ('Riyad Mahrez', 'r_wide_playmaker', 82),
   ('Philippe Coutinho', 'r_inverted_winger', 88), ('Philippe Coutinho', 'r_am', 85), ('Philippe Coutinho', 'r_mezzala', 70)) v(n, r, pr)
    ON p.name = v.n
ON CONFLICT DO NOTHING;
-- unnamed players still get the "Typical …" class for their attributes; the subs keep the base Player
-- ── the plan's slots ask for roles ──
INSERT INTO game_class_vars (class_id, position, var, value, note)
SELECT c.id, v.p, 'role', to_jsonb(v.r), v.n FROM game_classes c JOIN (VALUES
  ('klopp433', 'ST', 'r_false9', 'Firmino: drops into midfield'), ('klopp433', 'RW', 'r_inside_forward', ''), ('klopp433', 'LW', 'r_inside_forward', ''),
  ('ranieri442', 'ST#10', 'r_poacher', 'Vardy: on the last defender'), ('ranieri442', 'ST#11', 'r_pressing_forward', 'Okazaki: presses and drops'),
  ('ranieri442', 'CM', 'r_ball_winner', 'Kanté'), ('g433', 'ST', 'r_striker', ''), ('g433', 'RW', 'r_winger', ''), ('g433', 'LW', 'r_winger', ''),
  ('g442', 'ST', 'r_striker', ''), ('g4231', 'CAM', 'r_am', ''), ('g4231', 'CDM', 'r_pivot', '')) v(code, p, r, n) ON c.code = v.code;
COMMIT;
