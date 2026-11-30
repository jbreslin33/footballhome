-- 5194: 📜 Principle cards show the total sources next to the name (owner 11/30: "need total sources next to name").
-- Count = sources naming it as the same principle (the number the list is ranked by); overlaps stay in the Sources row.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', 'Taxonomy — principle source count by the name', 'taxonomy', 'pr_title_n', '· {n} sources', 921, true, false
 WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'taxonomy' AND tier = 'pr_title_n');
