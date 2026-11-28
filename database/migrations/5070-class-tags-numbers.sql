-- 5070 (2026-11-28): TAGS — the other ways a class belongs (owner 11/28: "we have to think of the oop as a way to classify but
-- not limit ourselves" · "instead of 1 off hard code we look to extend or override" · "i should be able to see all the '9'
-- classes right? or would that be strikers? or both and they are combined in some way?"). The inheritance tree says what a
-- class IS (one parent); tags say what else it belongs to, as many as it needs (like interfaces). First: shirt numbers —
-- a False 9 extends Striker and is tagged both 9 and 10.
BEGIN;
CREATE TABLE game_class_tags (class_id integer NOT NULL REFERENCES game_classes(id) ON DELETE CASCADE, tag text NOT NULL, PRIMARY KEY (class_id, tag));
INSERT INTO game_class_tags (class_id, tag)
SELECT c.id, t FROM game_classes c JOIN (VALUES
  ('r_gk', '{1}'), ('r_sweeper_keeper', '{1}'),
  ('r_fb', '{2,3}'), ('r_wing_back', '{2,3}'), ('r_inverted_fb', '{2,3}'),
  ('r_cb', '{4,5}'), ('r_bpcb', '{4,5}'), ('r_stopper', '{4,5}'), ('r_libero', '{4,5}'),
  ('r_pivot', '{6}'), ('r_anchor', '{6}'), ('r_regista', '{6}'),
  ('r_cm', '{8}'), ('r_box_to_box', '{8}'), ('r_mezzala', '{8}'), ('r_ball_winner', '{8,6}'),
  ('r_am', '{10}'), ('r_trequartista', '{10}'), ('r_shadow_striker', '{10,9}'),
  ('r_winger', '{7,11}'), ('r_inverted_winger', '{7,11}'), ('r_inside_forward', '{7,11}'), ('r_wide_playmaker', '{7,11,10}'),
  ('r_striker', '{9}'), ('r_pressing_forward', '{9}'), ('r_target_man', '{9}'), ('r_poacher', '{9}'),
  ('r_false9', '{9,10}'), ('r_false9_guardiola', '{9,10}'), ('r_false9_klopp', '{9,10}'), ('r_false9_spalletti', '{9,10}')) v(code, tags)
  ON c.code = v.code, unnest(v.tags::text[]) t;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: by number', 'taxonomy', 'cls_by_number', 'By number', 826, true, false),
 ('Football', 'Taxonomy — classes: the tree', 'taxonomy', 'cls_tree', 'The tree', 827, true, false),
 ('Football', 'Taxonomy — classes: tag view intro', 'taxonomy', 'cls_tag_intro', 'Every class tagged {tag}, wherever it sits in the tree — a class has one parent (what it IS) and as many tags as it needs (what else it is).', 828, true, false);
COMMIT;
