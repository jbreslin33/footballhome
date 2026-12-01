-- 5212: 🗺 A game model = the universal principles (inherited) + its own choices on top (owner 12/01: game models
-- "contain the top 5 or 6 principles"? → they don't write them down — "superfluous" "yet important").  Checked: of the
-- 64 models mapped to principle cards, none names all of the fundamentals (best: 3 attacking + 4 defending); Balance
-- and Cover almost never — yet they break on ~1 in 6 open-play goals (docs/goals-conceded-vs-principles.md).  So the
-- page shows every model inheriting every fundamental principle, and only its CHOICES on top: what it puts first
-- (in its own words when it says how), and what it gives up on purpose.
--
-- "Gives up on purpose" = emphasis 0 on game_model_principles (the scale becomes 0 gives it up … 3 puts it first).
-- No model is set to 0 yet: each one needs a source saying so.
BEGIN;
ALTER TABLE game_model_principles DROP CONSTRAINT game_model_principles_emphasis_check;
ALTER TABLE game_model_principles ADD CONSTRAINT game_model_principles_emphasis_check CHECK (emphasis BETWEEN 0 AND 3);
COMMENT ON COLUMN game_model_principles.emphasis IS '0 = gives it up on purpose (a trade-off) · 1 low · 2 normal · 3 puts it first';

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — game model inherits', 'taxonomy', 'gm_inherits', 'Inherits all {n} universal principles', 662, true, false),
 ('Football', 'Taxonomy — game model puts first', 'taxonomy', 'gm_first', 'Puts first', 663, true, false),
 ('Football', 'Taxonomy — game model gives up', 'taxonomy', 'gm_gives_up', 'Gives up on purpose', 664, true, false),
 ('Football', 'Taxonomy — game model also names', 'taxonomy', 'gm_also', 'Also names', 665, true, false),
 ('Football', 'Taxonomy — game model unmapped', 'taxonomy', 'gm_unmapped', 'its choices are not mapped to principles yet', 666, true, false),
 ('Football', 'Taxonomy — game model universal heading', 'taxonomy', 'gm_univ_h', 'Universal principles — every model holds these', 667, true, false),
 ('Football', 'Taxonomy — game model universal note', 'taxonomy', 'gm_univ_note', 'Green = this model puts it first (tap for its own words) · red = gives it up on purpose · grey = inherited: it holds it like every team, without writing it down.', 668, true, false),
 ('Football', 'Taxonomy — game model own choices heading', 'taxonomy', 'gm_own_h', 'Its own choices, moment by moment', 669, true, false),
 ('Football', 'Taxonomy — game model side attack', 'taxonomy', 'gm_side_attack', 'With the ball', 670, true, false),
 ('Football', 'Taxonomy — game model side defend', 'taxonomy', 'gm_side_defend', 'Without the ball', 671, true, false);

UPDATE message_templates SET body = 'Every game model we hold — ours with the federations'' and the clubs''. A model never writes down the universal principles (no coach writes "cover the man pressing"); it holds them all and lists only its CHOICES on top: what it puts first, how it does it, what it gives up on purpose. So each card says what it inherits and what it chooses. Tap one for the whole model.'
 WHERE kind = 'taxonomy' AND tier = 'gm_intro';
COMMIT;
