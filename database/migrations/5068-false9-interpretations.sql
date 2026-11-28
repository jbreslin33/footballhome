-- 5068 (2026-11-28): a role's interpretations are its children too (owner 11/28: "even a false 9 would inherit from the 9
-- right? but there could be a false 9 class but then children who have diff interpretation?"). False 9 extends Striker;
-- Guardiola's (Messi), Klopp's (Firmino) and Spalletti's (Totti) false 9s extend False 9, each with its source and only
-- what it changes. Firmino points at Klopp's; Klopp's 4-3-3 asks its 9 for Klopp's.
BEGIN;
INSERT INTO game_sources (code, kind, title, verified) VALUES ('spalletti', 'coach', 'Luciano Spalletti: Roma''s false 9 (Totti), 2006/07', false)
  ON CONFLICT (code) DO NOTHING;
INSERT INTO game_classes (kind, code, title, parent_id, source_id, note, sort_order)
SELECT 'role', v.code, v.title, (SELECT id FROM game_classes WHERE code = 'r_false9'), (SELECT id FROM game_sources WHERE code = v.src), v.note, v.so
  FROM (VALUES
   ('r_false9_guardiola', 'Guardiola''s false 9 (Messi)', 'guardiola', 'Barcelona 2009-12: drops into the 10 space so midfield is 4 v 3, then arrives to finish.', 240),
   ('r_false9_klopp', 'Klopp''s false 9 (Firmino)', 'klopp', 'Liverpool: links the front three, and off the ball drops onto their 6 and presses from the front.', 241),
   ('r_false9_spalletti', 'Spalletti''s false 9 (Totti)', 'spalletti', 'Roma 2006/07, the original: drops deep to play the runners from midfield in behind.', 242)) v(code, title, src, note, so);
INSERT INTO game_class_methods (class_id, position, method, machine_code, state_code, concept_id, how)
SELECT (SELECT id FROM game_classes WHERE code = v.c), '', v.m, v.mc, v.sc, v.cid::smallint, v.how FROM (VALUES
  ('r_false9_guardiola', 'in_possession', 'support-ways', 'show_short', 93, 'drop into the 10 space — the extra man in midfield'),
  ('r_false9_guardiola', 'finish', 'box-ways', 'late_arrival', 236, 'then arrive in the box to finish'),
  ('r_false9_klopp', 'out_of_possession', 'role', 'third_defender', 107, 'drop onto their 6 — hide the pass into him'),
  ('r_false9_klopp', 'press', 'press-approach', 'curved', 253, 'press from the front, curving to cut the switch'),
  ('r_false9_klopp', 'in_possession', 'support-ways', 'third_man', 65, 'link the front three: wall passes and third-man runs'),
  ('r_false9_spalletti', 'in_possession', 'pass-ways', 'through_lines', 6, 'drop deep and play the runners in behind over the top')) v(c, m, mc, sc, cid, how);
INSERT INTO game_demo_player_roles (team_id, shirt, role_class_id, proficiency)
SELECT team_id, shirt, (SELECT id FROM game_classes WHERE code = 'r_false9_klopp'), 92 FROM game_demo_players WHERE name = 'Roberto Firmino'
ON CONFLICT DO NOTHING;
UPDATE game_class_vars SET value = '"r_false9_klopp"', note = 'Firmino: drops onto their 6, links the front three'
 WHERE var = 'role' AND position = 'ST' AND class_id = (SELECT id FROM game_classes WHERE code = 'klopp433');
COMMIT;
