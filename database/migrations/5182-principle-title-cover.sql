-- 5182: owner 11/30 — "for out of poss. i like cover as name for 3rd one better then depth". The title changes;
-- the old name stays on the card as another name (aka). Code was already cover.
UPDATE game_play_principles SET title = 'Cover', aka = 'depth; the second defender; cobertura' WHERE code = 'cover';
