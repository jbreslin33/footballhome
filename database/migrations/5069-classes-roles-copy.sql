-- 5069 (2026-11-28): the 🧱 Classes tab's role words.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: role heading', 'taxonomy', 'cls_kind_role', 'Role classes — positions, then the roles that specialise them, then their interpretations', 821, true, false),
 ('Football', 'Taxonomy — classes: his roles', 'taxonomy', 'cls_roles', 'Roles he can play (proficiency)', 822, true, false),
 ('Football', 'Taxonomy — classes: current', 'taxonomy', 'cls_current', 'current', 823, true, false),
 ('Football', 'Taxonomy — classes: asked', 'taxonomy', 'cls_asked', '{plan} asks his slot for: {role}', 824, true, false),
 ('Football', 'Taxonomy — classes: not his role', 'taxonomy', 'cls_not_his', '— a role he has never played (expect mistakes)', 825, true, false);
UPDATE message_templates SET body = 'Classes hold the KNOWLEDGE; the 🔀 State machines hold the MOMENT. A PLAN class (a formation, an interpretation, a coach''s version) says what each slot should do and which role it asks for; a ROLE class (a position, a role like False 9, its interpretations) says how that role is played; a PLAYER class (the man) holds his attributes and habits, and points at the roles he can play, each with a proficiency. Each class extends its parent and states only what it changes — bright rows are what it sets, faded rows are inherited (↑ from which class). Numbers are first cuts — examine and correct.'
 WHERE kind = 'taxonomy' AND tier = 'cls_intro';
COMMIT;
