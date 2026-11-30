-- 5192: 📜 No "Superiority" card on top of its four (owner 11/30: "superiority and num superioty lol. why 2x?").  Same
-- fix as Spread out (mig 5191): the parent counted its children's sources, so the same idea showed twice.  Its own
-- terms were numerical superiority filed one level up (Bayer, Queiroz → Numerical, same); RFEF's "juego de posición:
-- la posesión para generar superioridades" → Positional (same) + Numerical (overlaps).  The four (Seirulo's
-- superiorities) stand alone, with the parent's moments copied over; the parent row is deleted.
BEGIN;
-- Game models that named it (Nagelsmann Leipzig, De Zerbi Brighton) move to Numerical superiority.
WITH v(src, term, pcode, rel) AS (VALUES
 ('bayer',        'Crear superioridad numérica; evitar la igualdad; no permitir la inferioridad', 'numerical-superiority', 'same'),
 ('queiroz-1983', 'Criar superioridade numérica', 'numerical-superiority', 'same'),
 ('rfef',         'Juego de posición: la posesión para generar superioridades', 'positional-superiority', 'same'),
 ('rfef',         'Juego de posición: la posesión para generar superioridades', 'numerical-superiority', 'overlaps'))
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, v.rel
  FROM v JOIN game_sources s ON s.code = v.src
  JOIN game_source_principles t ON t.source_id = s.id AND t.term = v.term
  JOIN game_play_principles p ON p.code = v.pcode
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = EXCLUDED.relation;

INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT c.id, m.moment
  FROM game_play_principles par JOIN game_play_principle_moments m ON m.principle_id = par.id
  JOIN game_play_principles c ON c.parent_id = par.id
 WHERE par.code = 'superiority'
ON CONFLICT DO NOTHING;

UPDATE game_play_principles SET parent_id = NULL WHERE parent_id = (SELECT id FROM game_play_principles WHERE code = 'superiority');
-- Game models that named "Superiority" (Nagelsmann Leipzig, De Zerbi Brighton, in possession) → Numerical superiority.
INSERT INTO game_model_principles (model_id, principle_id, moment, emphasis, own_words)
SELECT mp.model_id, n.id, mp.moment, mp.emphasis, mp.own_words
  FROM game_model_principles mp JOIN game_play_principles s ON s.id = mp.principle_id AND s.code = 'superiority'
  CROSS JOIN game_play_principles n WHERE n.code = 'numerical-superiority'
ON CONFLICT DO NOTHING;
DELETE FROM game_model_principles WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'superiority');
DELETE FROM game_common_principle_links WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'superiority');
DELETE FROM game_play_principles WHERE code = 'superiority';
COMMIT;
