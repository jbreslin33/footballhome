-- 5072 (2026-11-28): the 🧱 Classes tab's link words.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes link: plays like', 'taxonomy', 'cls_link_plays_like', 'plays like', 829, true, false),
 ('Football', 'Taxonomy — classes link: played like by', 'taxonomy', 'cls_link_plays_like_in', 'played like by', 830, true, false),
 ('Football', 'Taxonomy — classes link: overlaps', 'taxonomy', 'cls_link_overlaps', 'overlaps', 831, true, false),
 ('Football', 'Taxonomy — classes link: defined against', 'taxonomy', 'cls_link_defined_against', 'defined against', 832, true, false),
 ('Football', 'Taxonomy — classes link: defines', 'taxonomy', 'cls_link_defined_against_in', 'defines', 833, true, false),
 ('Football', 'Taxonomy — classes link: same name', 'taxonomy', 'cls_link_same_name', 'same name, different meaning:', 834, true, false);
COMMIT;
