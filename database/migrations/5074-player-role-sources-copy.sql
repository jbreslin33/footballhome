-- 5074 (2026-11-28): the words for where a player's role number comes from.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: source curated', 'taxonomy', 'cls_src_curated', 'curated — set by someone who knows him', 835, true, false),
 ('Football', 'Taxonomy — classes: source experienced', 'taxonomy', 'cls_src_experienced', 'experienced — his listed position: his attributes against the role''s demands', 836, true, false),
 ('Football', 'Taxonomy — classes: source derived', 'taxonomy', 'cls_src_derived', 'derived — a role he has not played: his attributes against its demands, less 30% for inexperience', 837, true, false);
UPDATE message_templates SET body = 'Roles he can play — bold set by someone who knows him, plain his listed position, italic worked out from his attributes' WHERE kind = 'taxonomy' AND tier = 'cls_roles';
COMMIT;
