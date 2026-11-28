-- 5065 (2026-11-28): CLASSES — plan classes (formation interpretations, coaches) and player classes (archetypes →
-- individuals), each with VARIABLES and METHODS, inheriting from a parent and stating only what it overrides (owner
-- 11/28: "each interpretation is a class" · "with vars and methods" · "and inheritance etc" · "really the players are
-- classes too" · "lets just build it and give out attributes too lol and examine after" · "examining a real thing is
-- better during dev"). Machines hold the MOMENT; classes hold the KNOWLEDGE: a machine's transition asks a plan method
-- (when do I press?), its state asks a plan method (how?), and the player's class filters it (can he, does he know it?).
-- Labels only for now — the engine does not read classes yet (Pass 2).
BEGIN;
CREATE TABLE game_classes (
  id serial PRIMARY KEY, kind text NOT NULL CHECK (kind IN ('plan', 'player')), code text NOT NULL UNIQUE, title text NOT NULL,
  parent_id integer REFERENCES game_classes(id), source_id integer REFERENCES game_sources(id),
  formation_code text, note text NOT NULL DEFAULT '', sort_order smallint NOT NULL DEFAULT 0);
-- a variable: per class, per position ('' = the whole class; 'ST#10' = that one slot) — only what this class sets
CREATE TABLE game_class_vars (
  class_id integer NOT NULL REFERENCES game_classes(id) ON DELETE CASCADE, position text NOT NULL DEFAULT '',
  var text NOT NULL, value jsonb NOT NULL, note text NOT NULL DEFAULT '', PRIMARY KEY (class_id, position, var));
-- a method: per class, per position — which machine state / transition it uses, its card, in words
CREATE TABLE game_class_methods (
  class_id integer NOT NULL REFERENCES game_classes(id) ON DELETE CASCADE, position text NOT NULL DEFAULT '',
  method text NOT NULL, machine_code text REFERENCES game_machines(code), state_code text,
  concept_id smallint REFERENCES game_concepts(id), how text NOT NULL, PRIMARY KEY (class_id, position, method));
ALTER TABLE game_demo_teams ADD COLUMN plan_class_id integer REFERENCES game_classes(id);
ALTER TABLE game_demo_players ADD COLUMN player_class_id integer REFERENCES game_classes(id);
INSERT INTO game_sources (code, kind, title, verified) VALUES ('ranieri', 'coach', 'Claudio Ranieri: Leicester City 2015/16', false)
  ON CONFLICT (code) DO NOTHING;

CREATE FUNCTION pg_temp.cls(k text, c text, t text, parent text, src text, f text, n text, so int) RETURNS void AS $$
  INSERT INTO game_classes (kind, code, title, parent_id, source_id, formation_code, note, sort_order)
  VALUES (k, c, t, (SELECT id FROM game_classes WHERE code = parent), (SELECT id FROM game_sources WHERE code = src), f, n, so) $$ LANGUAGE sql;
CREATE FUNCTION pg_temp.v(c text, p text, var text, val jsonb, n text DEFAULT '') RETURNS void AS $$
  INSERT INTO game_class_vars (class_id, position, var, value, note) SELECT id, p, var, val, n FROM game_classes WHERE code = c $$ LANGUAGE sql;
CREATE FUNCTION pg_temp.m(c text, p text, meth text, mc text, sc text, cid int, how text) RETURNS void AS $$
  INSERT INTO game_class_methods (class_id, position, method, machine_code, state_code, concept_id, how)
  SELECT id, p, meth, mc, sc, cid::smallint, how FROM game_classes WHERE code = c $$ LANGUAGE sql;

-- ── PLAN CLASSES ──
SELECT pg_temp.cls('plan', 'g433', 'Generic 4-3-3', NULL, NULL, '4-3-3', 'The common way to play a 4-3-3: out of possession it becomes a 4-1-4-1 mid block, the wingers drop to track their full-backs, the 9 presses on his own.', 10);
SELECT pg_temp.cls('plan', 'modern433', 'Modern 4-3-3', 'g433', NULL, '4-3-3', 'The 4-3-3 board layout. Inherits everything — a class can be just a name.', 11);
SELECT pg_temp.cls('plan', 'klopp433', 'Klopp''s Liverpool 4-3-3', 'modern433', 'klopp', '4-3-3', 'Wingers stay high and narrow and press the centre-backs, curving in from the full-back; the 9 drops onto their 6. (Liverpool 2015/16 in our data line up 4-2-3-1 — Klopp''s first season.)', 12);
SELECT pg_temp.cls('plan', 'g442', 'Generic 4-4-2', NULL, NULL, '4-4-2', 'Two banks of four and two strikers: the wide men track their full-backs, one striker presses, one screens.', 20);
SELECT pg_temp.cls('plan', 'lowblock442', 'Low-block 4-4-2', 'g442', NULL, '4-4-2', 'The 4-4-2 dropped deep and narrow to protect the box.', 21);
SELECT pg_temp.cls('plan', 'ranieri442', 'Ranieri''s Leicester 4-4-2 (2015/16)', 'lowblock442', 'ranieri', '4-4-2', 'The low block with Vardy left on the last defender to run the channel and Okazaki dropping onto their pivot.', 22);
SELECT pg_temp.cls('plan', 'g4231', 'Generic 4-2-3-1', NULL, NULL, '4-2-3-1', 'The common 4-2-3-1: a double pivot screens, the 10 marks their 6, the 9 presses the centre-backs.', 30);

SELECT pg_temp.v('g433', '', 'oop_shape', '"4-1-4-1"'); SELECT pg_temp.v('g433', '', 'block_height', '"mid"'); SELECT pg_temp.v('g433', '', 'line_depth', '18');
SELECT pg_temp.v('g433', 'ST', 'matchup', '"their centre-back"');
SELECT pg_temp.m('g433', 'RW', 'out_of_possession', 'role', 'third_defender', 1, 'drop and track their full-back');
SELECT pg_temp.m('g433', 'LW', 'out_of_possession', 'role', 'third_defender', 1, 'drop and track their full-back');
SELECT pg_temp.m('g433', 'RW', 'press_trigger', 'role', 'first_defender', 166, 'their full-back receives');
SELECT pg_temp.m('g433', 'LW', 'press_trigger', 'role', 'first_defender', 166, 'their full-back receives');
SELECT pg_temp.m('g433', 'RW', 'press_approach', 'press-approach', 'straight', 275, 'straight and fast');
SELECT pg_temp.m('g433', 'LW', 'press_approach', 'press-approach', 'straight', 275, 'straight and fast');
SELECT pg_temp.m('g433', 'ST', 'out_of_possession', 'role', 'first_defender', 190, 'press their centre-back on his own, show him one way');
SELECT pg_temp.m('g433', 'ST', 'press_approach', 'press-arrival', 'side-on', 155, 'arrive side-on, show him one way');
SELECT pg_temp.m('g433', 'CDM', 'out_of_possession', 'role', 'third_defender', 191, 'screen the back four');
SELECT pg_temp.m('g433', 'CM', 'marking', 'marking-steps', 'pick_up', 160, 'press their 8s');

SELECT pg_temp.v('klopp433', '', 'block_height', '"high"'); SELECT pg_temp.v('klopp433', '', 'line_depth', '26');
SELECT pg_temp.v('klopp433', 'RW', 'spot', '{"x": 68, "y": 70}', 'high and narrow, between their centre-back and full-back');
SELECT pg_temp.v('klopp433', 'LW', 'spot', '{"x": 32, "y": 70}', 'high and narrow, between their centre-back and full-back');
SELECT pg_temp.v('klopp433', 'ST', 'spot', '{"x": 50, "y": 60}', 'dropped in front of their 6');
SELECT pg_temp.v('klopp433', 'ST', 'matchup', '"their 6"');
SELECT pg_temp.m('klopp433', 'RW', 'out_of_possession', 'role', 'third_defender', 254, 'stay high and narrow, between their centre-back and full-back');
SELECT pg_temp.m('klopp433', 'LW', 'out_of_possession', 'role', 'third_defender', 254, 'stay high and narrow, between their centre-back and full-back');
SELECT pg_temp.m('klopp433', 'RW', 'press_trigger', 'role', 'first_defender', 254, 'their centre-back receives');
SELECT pg_temp.m('klopp433', 'LW', 'press_trigger', 'role', 'first_defender', 254, 'their centre-back receives');
SELECT pg_temp.m('klopp433', 'RW', 'press_approach', 'press-approach', 'curved', 27, 'curved, outside-in: their full-back in his shadow');
SELECT pg_temp.m('klopp433', 'LW', 'press_approach', 'press-approach', 'curved', 27, 'curved, outside-in: their full-back in his shadow');
SELECT pg_temp.m('klopp433', 'RW', 'angle', 'engine-cover_shadow', 'on_the_lane', 163, 'hide the pass to their full-back');
SELECT pg_temp.m('klopp433', 'LW', 'angle', 'engine-cover_shadow', 'on_the_lane', 163, 'hide the pass to their full-back');
SELECT pg_temp.m('klopp433', 'ST', 'out_of_possession', 'role', 'third_defender', 107, 'drop onto their 6');
SELECT pg_temp.m('klopp433', 'ST', 'marking', 'engine-marking_scheme', 'watching', 107, 'their 6');
SELECT pg_temp.m('klopp433', 'ST', 'angle', 'engine-cover_shadow', 'hiding', 188, 'hide the pass into their 6');

SELECT pg_temp.v('g442', '', 'oop_shape', '"4-4-2"'); SELECT pg_temp.v('g442', '', 'block_height', '"mid"'); SELECT pg_temp.v('g442', '', 'line_depth', '18');
SELECT pg_temp.m('g442', 'RM', 'out_of_possession', 'role', 'third_defender', 1, 'track their full-back');
SELECT pg_temp.m('g442', 'LM', 'out_of_possession', 'role', 'third_defender', 1, 'track their full-back');
SELECT pg_temp.m('g442', 'ST', 'out_of_possession', 'role', 'first_defender', 103, 'one presses the ball, the other screens their pivot');
SELECT pg_temp.m('g442', 'CM', 'out_of_possession', 'role', 'third_defender', 191, 'screen in front of the back four');

SELECT pg_temp.v('lowblock442', '', 'block_height', '"low"'); SELECT pg_temp.v('lowblock442', '', 'line_depth', '12');
SELECT pg_temp.v('lowblock442', 'CB', 'depth_shift', '-6', 'the line 6 deeper');
SELECT pg_temp.v('lowblock442', 'RB', 'depth_shift', '-6'); SELECT pg_temp.v('lowblock442', 'LB', 'depth_shift', '-6');
SELECT pg_temp.v('lowblock442', 'RM', 'depth_shift', '-8', 'the midfield 8 deeper'); SELECT pg_temp.v('lowblock442', 'LM', 'depth_shift', '-8');
SELECT pg_temp.v('lowblock442', 'RM', 'width_shift', '-7', 'and narrower'); SELECT pg_temp.v('lowblock442', 'LM', 'width_shift', '-7');
SELECT pg_temp.m('lowblock442', '', 'out_of_possession', 'block-ways', 'compact', 165, 'drop deep and narrow — protect the box');

SELECT pg_temp.v('ranieri442', 'ST#10', 'depth_shift', '6', 'Vardy''s slot: stays on the last defender');
SELECT pg_temp.v('ranieri442', 'ST#11', 'depth_shift', '-10', 'Okazaki''s slot: drops onto their pivot');
SELECT pg_temp.m('ranieri442', 'ST#10', 'out_of_possession', 'role', 'third_defender', NULL, 'stay on the last defender, ready to run the channel');
SELECT pg_temp.m('ranieri442', 'ST#11', 'out_of_possession', 'role', 'third_defender', 112, 'drop onto their pivot — a 4-4-1-1 off the ball');
SELECT pg_temp.m('ranieri442', 'RM', 'press_trigger', 'role', 'first_defender', 166, 'a pass into their full-back');
SELECT pg_temp.m('ranieri442', 'LM', 'press_trigger', 'role', 'first_defender', 166, 'a pass into their full-back');

SELECT pg_temp.v('g4231', '', 'oop_shape', '"4-4-1-1"'); SELECT pg_temp.v('g4231', '', 'block_height', '"mid"'); SELECT pg_temp.v('g4231', '', 'line_depth', '18');
SELECT pg_temp.m('g4231', 'CDM', 'out_of_possession', 'role', 'third_defender', 191, 'the double pivot screens the back four');
SELECT pg_temp.m('g4231', 'CAM', 'marking', 'engine-marking_scheme', 'watching', 107, 'mark their 6');
SELECT pg_temp.m('g4231', 'ST', 'out_of_possession', 'role', 'first_defender', 190, 'press their centre-backs');
SELECT pg_temp.m('g4231', 'RW', 'out_of_possession', 'role', 'third_defender', 1, 'track their full-back');
SELECT pg_temp.m('g4231', 'LW', 'out_of_possession', 'role', 'third_defender', 1, 'track their full-back');

-- ── PLAYER CLASSES: a root, archetypes by position, a few specialisations, named individuals ──
SELECT pg_temp.cls('player', 'p_player', 'Player', NULL, NULL, NULL, 'Every footballer: the default attributes and the generic way of doing every method.', 100);
SELECT pg_temp.v('p_player', '', a, to_jsonb(r)) FROM (VALUES ('pace', 60), ('acceleration', 60), ('stamina', 65), ('positioning', 60), ('pressing', 55),
       ('marking', 55), ('passing', 60), ('first_touch', 60), ('dribbling', 55), ('finishing', 50), ('reading', 55)) x(a, r);
SELECT pg_temp.m('p_player', '', 'press', 'press-phases', 'approach', 190, 'the generic press: approach, arrival, then the 1v1');
SELECT pg_temp.cls('player', 'p_gk', 'Goalkeeper', 'p_player', NULL, NULL, '', 101);
SELECT pg_temp.cls('player', 'p_cb', 'Centre-back', 'p_player', NULL, NULL, '', 102);
SELECT pg_temp.cls('player', 'p_fb', 'Full-back', 'p_player', NULL, NULL, '', 103);
SELECT pg_temp.cls('player', 'p_pivot', 'Holding midfielder', 'p_player', NULL, NULL, '', 104);
SELECT pg_temp.cls('player', 'p_cm', 'Central midfielder', 'p_player', NULL, NULL, '', 105);
SELECT pg_temp.cls('player', 'p_am', 'Attacking midfielder', 'p_player', NULL, NULL, '', 106);
SELECT pg_temp.cls('player', 'p_winger', 'Winger', 'p_player', NULL, NULL, '', 107);
SELECT pg_temp.cls('player', 'p_striker', 'Striker', 'p_player', NULL, NULL, '', 108);
SELECT pg_temp.v(c, '', a, to_jsonb(r)) FROM (VALUES
  ('p_cb', 'marking', 75), ('p_cb', 'positioning', 72), ('p_cb', 'pace', 58),
  ('p_fb', 'pace', 72), ('p_fb', 'stamina', 75), ('p_fb', 'marking', 65),
  ('p_pivot', 'positioning', 72), ('p_pivot', 'reading', 70), ('p_pivot', 'passing', 68),
  ('p_cm', 'stamina', 75), ('p_cm', 'passing', 70), ('p_cm', 'pressing', 62),
  ('p_am', 'passing', 72), ('p_am', 'first_touch', 72), ('p_am', 'dribbling', 68),
  ('p_winger', 'pace', 78), ('p_winger', 'acceleration', 78), ('p_winger', 'dribbling', 70),
  ('p_striker', 'finishing', 72), ('p_striker', 'pace', 70), ('p_striker', 'pressing', 60)) x(c, a, r);
-- what an archetype knows of the cards that matter to it (0-100) — individuals override
SELECT pg_temp.v(c, '', 'knows:' || cid, to_jsonb(r), t) FROM (VALUES
  ('p_winger', 27, 55, 'Press on the cover shadow'), ('p_winger', 1, 60, 'Mark a dangerous man'),
  ('p_striker', 190, 60, 'Close down the man on the ball'), ('p_striker', 107, 45, 'The 10 takes their 6'),
  ('p_cb', 9, 70, 'Hold the line'), ('p_cb', 158, 70, 'Where to stand on your man'),
  ('p_pivot', 191, 70, 'Screen the back four'), ('p_cm', 160, 60, 'Your direct opponent'),
  ('p_fb', 10, 65, 'Show him the touchline')) x(c, cid, r, t);
SELECT pg_temp.cls('player', 'p_inverted_winger', 'Inverted winger', 'p_winger', NULL, NULL, 'Cuts inside onto his stronger foot.', 110);
SELECT pg_temp.m('p_inverted_winger', '', 'take_on', 'carry-ways', 'beat_man', 39, 'cut inside onto his stronger foot');
SELECT pg_temp.cls('player', 'p_pressing_forward', 'Pressing forward', 'p_striker', NULL, NULL, 'Presses first and never stops.', 111);
SELECT pg_temp.v('p_pressing_forward', '', 'pressing', '78'); SELECT pg_temp.v('p_pressing_forward', '', 'stamina', '80');
SELECT pg_temp.m('p_pressing_forward', '', 'out_of_possession', 'role', 'first_defender', 48, 'press first, then the next man, relentless');
SELECT pg_temp.cls('player', 'p_ball_winner', 'Ball-winning midfielder', 'p_cm', NULL, NULL, 'Reads the pass and wins it.', 112);
SELECT pg_temp.v('p_ball_winner', '', 'reading', '80'); SELECT pg_temp.v('p_ball_winner', '', 'pressing', '78');
SELECT pg_temp.v('p_ball_winner', '', 'knows:20', '75', 'Read the pass');
-- named players (illustrative numbers — examine and correct)
SELECT pg_temp.cls('player', 'p_vardy', 'Jamie Vardy', 'p_pressing_forward', NULL, NULL, 'Leicester 2015/16.', 120);
SELECT pg_temp.v('p_vardy', '', 'pace', '95'); SELECT pg_temp.v('p_vardy', '', 'acceleration', '94'); SELECT pg_temp.v('p_vardy', '', 'finishing', '84');
SELECT pg_temp.m('p_vardy', '', 'habit', NULL, NULL, 180, 'always on the shoulder of the last defender');
SELECT pg_temp.cls('player', 'p_okazaki', 'Shinji Okazaki', 'p_pressing_forward', NULL, NULL, 'Leicester 2015/16.', 121);
SELECT pg_temp.v('p_okazaki', '', 'pressing', '88'); SELECT pg_temp.v('p_okazaki', '', 'stamina', '90'); SELECT pg_temp.v('p_okazaki', '', 'knows:112', '80', 'Press their pivot dropping in');
SELECT pg_temp.cls('player', 'p_kante', 'N''Golo Kanté', 'p_ball_winner', NULL, NULL, 'Leicester 2015/16.', 122);
SELECT pg_temp.v('p_kante', '', 'reading', '95'); SELECT pg_temp.v('p_kante', '', 'pressing', '94'); SELECT pg_temp.v('p_kante', '', 'stamina', '96');
SELECT pg_temp.v('p_kante', '', 'knows:20', '95', 'Read the pass');
SELECT pg_temp.cls('player', 'p_mahrez', 'Riyad Mahrez', 'p_inverted_winger', NULL, NULL, 'Leicester 2015/16.', 123);
SELECT pg_temp.v('p_mahrez', '', 'dribbling', '90'); SELECT pg_temp.v('p_mahrez', '', 'first_touch', '90');
SELECT pg_temp.cls('player', 'p_firmino', 'Roberto Firmino', 'p_pressing_forward', NULL, NULL, 'Liverpool 2015/16.', 124);
SELECT pg_temp.v('p_firmino', '', 'pressing', '86'); SELECT pg_temp.v('p_firmino', '', 'knows:107', '88', 'The 10 takes their 6');
SELECT pg_temp.v('p_firmino', '', 'knows:188', '80', 'Deter the pass');
SELECT pg_temp.cls('player', 'p_coutinho', 'Philippe Coutinho', 'p_inverted_winger', NULL, NULL, 'Liverpool 2015/16.', 125);
SELECT pg_temp.v('p_coutinho', '', 'dribbling', '88'); SELECT pg_temp.v('p_coutinho', '', 'knows:27', '70', 'Press on the cover shadow');

-- ── assignments: every team → its plan class; every player → his class ──
UPDATE game_demo_teams t SET plan_class_id = (SELECT c.id FROM game_classes c WHERE c.code = CASE
   WHEN t.name = 'Liverpool' THEN 'klopp433' WHEN t.name = 'Leicester City' THEN 'ranieri442'
   WHEN t.formation_code = '4-3-3' THEN 'g433' WHEN t.formation_code = '4-4-2' THEN 'g442' WHEN t.formation_code = '4-2-3-1' THEN 'g4231' END);
UPDATE game_demo_players SET player_class_id = (SELECT id FROM game_classes WHERE code = CASE position
   WHEN 'GK' THEN 'p_gk' WHEN 'CB' THEN 'p_cb' WHEN 'RB' THEN 'p_fb' WHEN 'LB' THEN 'p_fb' WHEN 'CDM' THEN 'p_pivot'
   WHEN 'CM' THEN 'p_cm' WHEN 'CAM' THEN 'p_am' WHEN 'RW' THEN 'p_winger' WHEN 'LW' THEN 'p_winger' WHEN 'RM' THEN 'p_winger'
   WHEN 'LM' THEN 'p_winger' WHEN 'ST' THEN 'p_striker' ELSE 'p_player' END);
UPDATE game_demo_players p SET player_class_id = (SELECT id FROM game_classes WHERE code = v.c)
  FROM (VALUES ('Jamie Vardy', 'p_vardy'), ('Shinji Okazaki', 'p_okazaki'), ('N''Golo Kanté', 'p_kante'), ('Riyad Mahrez', 'p_mahrez'),
               ('Roberto Firmino', 'p_firmino'), ('Philippe Coutinho', 'p_coutinho')) v(n, c)
 WHERE p.name = v.n;
COMMIT;
