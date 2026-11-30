-- 5191: 📜 No "Spread out" card — just Width and Depth (owner 11/30: "wait spread out should not be by itself right? it
-- should be split into width and depth right?").  Undoes the parent from mig 5189: Width and Depth stand alone,
-- Indonesia's umbrella term "spread out (menyebar)" overlaps both (it names width and depth separately as well),
-- "dispersal / spread out" go on both cards as other names, and the x-spread-out row is deleted.
BEGIN;
UPDATE game_play_principles SET parent_id = NULL WHERE code IN ('width', 'x-attacking-depth');

INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, 'overlaps'
  FROM game_sources s JOIN game_source_principles t ON t.source_id = s.id AND t.term = 'spread out (menyebar)'
  JOIN game_play_principles p ON p.code IN ('width', 'x-attacking-depth')
 WHERE s.code = 'fed-indonesia'
ON CONFLICT (term_id, principle_id) DO NOTHING;

DELETE FROM game_common_principle_links WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'x-spread-out');
DELETE FROM game_play_principles WHERE code = 'x-spread-out';

UPDATE game_play_principles SET aka = 'stretch them wide; dispersal; spread out; amplitud; Breite; 幅' WHERE code = 'width';
UPDATE game_play_principles SET aka = 'length; stretch them long; dispersal; spread out; profundidad; profondeur; Tiefe; 深さ' WHERE code = 'x-attacking-depth';
COMMIT;
