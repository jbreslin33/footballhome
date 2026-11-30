-- 5186: 📜 Delay as its own principle (owner 11/30: "i thought there was a def principle of delay until you have
-- numbers. is that a transition principle?" · "it was called delay from what i remember but not the pressure delay" ·
-- "the oppositi really. drop until you are 1 up then pressure").  A team transition principle, the other answer to
-- Immediate regain when we lose it: they have the numbers → drop, goal-side and compact, until we are one up at the
-- ball, then Pressure.  The first defender's "delay" (Wade, USSF D, JFA 遅らせる …) stays on Pressure; only the
-- sources that describe the team version link here: USSF D licence "Delay counterattacks to allow our players to
-- recover and reorganize" (same) and Stockport academy "3 D's: delay, deny, dictate — then re-press" (overlaps).
BEGIN;

INSERT INTO game_play_principles (code, side, title, aka, definition, is_not, sort_order, level)
SELECT 'delay', 'defend', 'Delay',
       'drop until we''re one up; delay the counter; recover and reorganise',
       'When we lose it and they have the numbers, don''t press: drop back, goal-side and compact, in front of the ball, until we are one up at the ball. Then pressure.',
       'Not the first defender holding one man up (that is Pressure), and not dropping forever: the moment we are one up, or the ball is loose, we press.',
       91, 'fundamental'
 WHERE NOT EXISTS (SELECT 1 FROM game_play_principles WHERE code = 'delay');

INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT p.id, 'to_defend' FROM game_play_principles p
 WHERE p.code = 'delay'
   AND NOT EXISTS (SELECT 1 FROM game_play_principle_moments m WHERE m.principle_id = p.id AND m.moment = 'to_defend');

-- USSF D "Delay counterattacks … recover and reorganize": the team version → Delay (same), no longer Pressure.
DELETE FROM game_common_principle_links
 WHERE term_id = (SELECT t.id FROM game_source_principles t JOIN game_sources s ON s.id = t.source_id
                   WHERE s.code = 'ussf-d-licence' AND t.term LIKE 'Delay counterattacks%')
   AND principle_id = (SELECT id FROM game_play_principles WHERE code = 'pressure');
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, v.rel
  FROM (VALUES ('ussf-d-licence', 'Delay counterattacks%', 'same'),
               ('club-stockport-academy', '3 D''s: delay, deny, dictate%', 'overlaps')) AS v(src, term, rel)
  JOIN game_sources s ON s.code = v.src
  JOIN game_source_principles t ON t.source_id = s.id AND t.term LIKE v.term
  JOIN game_play_principles p ON p.code = 'delay'
ON CONFLICT DO NOTHING;

-- Pressure keeps the first defender's delay, named so it isn't mistaken for this one.
UPDATE game_play_principles SET aka = 'the first defender''s delay; the first defender; contención' WHERE code = 'pressure';

COMMIT;
