-- 5066 (2026-11-28): the 🧱 Classes tab's words.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — tab: classes', 'taxonomy', 'tab_classes', '🧱 Classes', 698, true, false),
 ('Football', 'Taxonomy — classes intro', 'taxonomy', 'cls_intro', 'Classes hold the KNOWLEDGE; the 🔀 State machines hold the MOMENT. A plan class (a formation, an interpretation, a coach''s version) says what each position should do; a player class (an archetype, then the man himself) says how well he can and what he knows. Each class extends its parent and states only what it changes — bright rows are what it sets, faded rows are inherited (↑ from which class). Every tick a machine asks: the plan''s method (what should I do?) and his class (can I, do I know it?). Numbers are first cuts — examine and correct.', 810, true, false),
 ('Football', 'Taxonomy — classes: plan heading', 'taxonomy', 'cls_kind_plan', 'Plan classes — formations, interpretations, coaches', 811, true, false),
 ('Football', 'Taxonomy — classes: player heading', 'taxonomy', 'cls_kind_player', 'Player classes — archetypes, then the men themselves', 812, true, false),
 ('Football', 'Taxonomy — classes: variables', 'taxonomy', 'cls_vars', 'Variables', 813, true, false),
 ('Football', 'Taxonomy — classes: methods', 'taxonomy', 'cls_methods', 'Methods', 814, true, false),
 ('Football', 'Taxonomy — classes: extends', 'taxonomy', 'cls_extends', 'extends', 815, true, false),
 ('Football', 'Taxonomy — classes: sets', 'taxonomy', 'cls_sets', 'sets', 816, true, false),
 ('Football', 'Taxonomy — classes: whole class', 'taxonomy', 'cls_all', 'all', 817, true, false),
 ('Football', 'Taxonomy — classes: knows', 'taxonomy', 'cls_knows', 'knows', 818, true, false),
 ('Football', 'Taxonomy — classes: used by', 'taxonomy', 'cls_used_by', 'Used by:', 819, true, false),
 ('Football', 'Taxonomy — classes: no source', 'taxonomy', 'cls_no_source', 'the catalogue''s common way', 820, true, false);
COMMIT;
