-- 3114 (2026-11-28): wording for the figures line on youth team-card boxes.
-- Owner: "i do not see attendance stats on card" — the 📊 figures (mig 3112)
-- were on the list cards only; the #teams team-card boxes now carry a short
-- line too: trials attended · practices made / held in the last 3 weeks.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Roster sheet', 'Youth team-card box — trials attended · practices last N weeks ({trials} {recent} {recent_of} {weeks})',
       'roster_sheet', 'tc_box_figures', NULL, '🧪{trials} · 📊{recent}/{recent_of}', 1048, true, true, false
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'roster_sheet' AND m.tier = 'tc_box_figures');
INSERT INTO schema_migrations (filename) VALUES ('3114-team-card-box-figures-copy.sql') ON CONFLICT DO NOTHING;
COMMIT;
