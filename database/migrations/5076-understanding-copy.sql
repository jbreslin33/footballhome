-- 5076 (2026-11-28): the words for a player's understanding of his slot in each plan.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: understands', 'taxonomy', 'cls_understands', 'Understands his slot in each plan (the slot''s cards × what he knows × familiarity — hover for his weakest card)', 838, true, false),
 ('Football', 'Taxonomy — classes: weakest card', 'taxonomy', 'cls_weakest', 'weakest card: {card} ({pct})', 839, true, false),
 ('Football', 'Taxonomy — classes: his plan', 'taxonomy', 'cls_his_plan', 'his team''s plan', 840, true, false);
COMMIT;
