-- 5202: 📜 Partial libero merged into Delay (owner 11/30: "even the partial libero is under delay").  The one-player
-- version of the same rule — outnumbered, don't press the 1v2, stand between your man and the more dangerous one
-- until we have the advantage — so its sources (Box Midfield p.26, Pivots p.31, Simeone p.254; Bielsa p.24 already
-- on Delay) move to Delay, "partial libero / cover two" go on Delay's other names and words, and the card goes.
BEGIN;
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT l.term_id, d.id, l.relation
  FROM game_common_principle_links l JOIN game_play_principles x ON x.id = l.principle_id AND x.code = 'partial-libero'
  CROSS JOIN game_play_principles d WHERE d.code = 'delay'
ON CONFLICT (term_id, principle_id) DO UPDATE
  SET relation = CASE WHEN game_common_principle_links.relation = 'same' OR EXCLUDED.relation = 'same' THEN 'same' ELSE EXCLUDED.relation END;
DELETE FROM game_common_principle_links WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'partial-libero');
DELETE FROM game_play_principles WHERE code = 'partial-libero';

UPDATE game_play_principles
   SET aka = 'don''t press without the advantage; drop until we''re one up; partial libero; cover two; control and restraint; patience; never accept being outnumbered; delay the counter; recover and reorganise',
       definition = 'Don''t pressure unless we have the advantage. Without it — usually outnumbered, often the moment we lose it — stay on our feet, drop goal-side and compact in front of the ball, slow them and keep them in front, until we are one up at the ball or the ball gives us the edge (a bad touch, a back to goal, a slow or square pass). Then pressure. One man against two does the same: partly free himself from his man and stand between the two, covering both, until help arrives (the partial libero).'
 WHERE code = 'delay';
COMMIT;
