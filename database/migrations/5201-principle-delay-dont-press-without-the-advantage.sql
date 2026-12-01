-- 5201: 📜 Delay = don't pressure unless we have the advantage (owner 11/30: "stop their progress and control and
-- restraint and numerical superiority all hint at my delay — all could fall under delay until you have those
-- things" · "don't pressure unless you have superiority etc").
--   Control and restraint merged into Delay (Wade, FA, USSF D, JFA: patient, on your feet, wait for the moment).
--   Numerical superiority keeps its attacking terms; its defending ones also count on Delay: Wales "Defend the
--   Overload" (same), South America "No permite la inferioridad numérica" and Bayer "evitar la igualdad; no permitir
--   la inferioridad" (part_of).
--   Stop their progress kept; its brake-type terms overlap Delay (Tahiti freiner, USSF D stop them playing forward,
--   Tanzania deny) — its high-press terms (KNVB, Sweden, Brazil) don't.
--   Delay now sits in out of possession too, and its words say the advantage, not only numbers.
BEGIN;
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT l.term_id, d.id, l.relation
  FROM game_common_principle_links l JOIN game_play_principles c ON c.id = l.principle_id AND c.code = 'control-restraint'
  CROSS JOIN game_play_principles d WHERE d.code = 'delay'
ON CONFLICT (term_id, principle_id) DO UPDATE
  SET relation = CASE WHEN game_common_principle_links.relation = 'same' OR EXCLUDED.relation = 'same' THEN 'same' ELSE EXCLUDED.relation END;
INSERT INTO game_model_principles (model_id, principle_id, moment, emphasis, own_words)
SELECT mp.model_id, d.id, mp.moment, mp.emphasis, mp.own_words
  FROM game_model_principles mp JOIN game_play_principles c ON c.id = mp.principle_id AND c.code = 'control-restraint'
  CROSS JOIN game_play_principles d WHERE d.code = 'delay'
ON CONFLICT DO NOTHING;
DELETE FROM game_model_principles WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'control-restraint');
DELETE FROM game_common_principle_links WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'control-restraint');
DELETE FROM game_play_principles WHERE code = 'control-restraint';

WITH v(src, term, rel) AS (VALUES
 ('fed-wales',               'Defend the Overload', 'same'),
 ('fed-south-america',       'No permite la inferioridad numérica', 'part_of'),
 ('bayer',                   'Crear superioridad numérica; evitar la igualdad; no permitir la inferioridad', 'part_of'),
 ('fed-tahiti-ftf-u15-2023', 'Freiner la progression', 'overlaps'),
 ('ussf-d-licence',          'Stop the other team from playing forward', 'overlaps'),
 ('fed-tanzania',            'Delay - Deny - Restrict (deny)', 'overlaps'))
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, v.rel
  FROM v JOIN game_sources s ON s.code = v.src
  JOIN game_source_principles t ON t.source_id = s.id AND t.term = v.term
  JOIN game_play_principles p ON p.code = 'delay'
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = EXCLUDED.relation;

UPDATE game_play_principles
   SET aka = 'don''t press without the advantage; drop until we''re one up; control and restraint; patience; never accept being outnumbered; delay the counter; recover and reorganise',
       definition = 'Don''t pressure unless we have the advantage. Without it — usually outnumbered, often the moment we lose it — stay on our feet, drop goal-side and compact in front of the ball, slow them and keep them in front, until we are one up at the ball or the ball gives us the edge (a bad touch, a back to goal, a slow or square pass). Then pressure.',
       is_not = 'Not backing off forever, and not the first defender alone (that is Pressure): the moment we have the advantage, we press.'
 WHERE code = 'delay';
INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT id, 'out_of_possession' FROM game_play_principles WHERE code = 'delay' ON CONFLICT DO NOTHING;
COMMIT;
