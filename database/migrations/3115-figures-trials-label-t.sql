-- 3115 (2026-11-28): trials figure reads "T: n" — owner "T: = total trials made".
BEGIN;
UPDATE message_templates SET body = 'T: {trials} · 📊 {recent}/{recent_of} last {weeks} wks', updated_at = now()
 WHERE kind = 'roster_sheet' AND tier = 'board_chip_figures';
UPDATE message_templates SET body = 'T: {trials} · 📊 {recent}/{recent_of}', updated_at = now()
 WHERE kind = 'roster_sheet' AND tier = 'tc_box_figures';
UPDATE message_templates SET body = 'T = total trials made: {trials} of {trials_held} · Practices in the last {weeks} weeks: {recent} of {recent_of}', updated_at = now()
 WHERE kind = 'roster_sheet' AND tier = 'board_chip_figures_tip';
INSERT INTO schema_migrations (filename) VALUES ('3115-figures-trials-label-t.sql') ON CONFLICT DO NOTHING;
COMMIT;
