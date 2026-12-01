-- 5198: 📜 Delay in Bielsa is the whole team, not just the libero (owner 11/30: "not just libero").  Thirteen Steps
-- (game_sources 483): p.24 on a loss every player finds his man, else cuts the lane and delays progression → same
-- (was overlaps); p.37 the minus-one press — press the build-up with one fewer, everyone else man-marks behind,
-- "delay attacks while the rest lock onto their men" — so the team is never a man short at the back → same.
BEGIN;
UPDATE game_common_principle_links l SET relation = 'same'
  FROM game_source_principles t, game_play_principles p
 WHERE l.term_id = t.id AND l.principle_id = p.id AND p.code = 'delay'
   AND t.source_id = 483 AND t.term = 'On a loss: find your man, else cut the lane and delay progression';
DELETE FROM game_source_principles WHERE source_id = 483 AND term = 'Minus-one press: press the build-up one short, man-mark behind, delay while the rest lock on';
WITH ins AS (
  INSERT INTO game_source_principles (source_id, term, lang, level, side, locator, verified)
  VALUES (483, 'Minus-one press: press the build-up one short, man-mark behind, delay while the rest lock on', 'en', 'sub', 'defend', 'p.37', true)
  RETURNING id)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT ins.id, p.id, 'same' FROM ins, game_play_principles p WHERE p.code = 'delay';
COMMIT;
