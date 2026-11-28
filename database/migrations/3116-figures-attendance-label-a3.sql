-- 3116 (2026-11-28): the 3-week practice figure reads "A3: n" — owner "A3:
-- total attending in last 3 weeks" (after "T: = total trials made", mig 3115).
-- Cards show the counts; the hover keeps "of how many".
BEGIN;
UPDATE message_templates SET body = 'T: {trials} · A3: {recent}', updated_at = now()
 WHERE kind = 'roster_sheet' AND tier IN ('board_chip_figures', 'tc_box_figures');
UPDATE message_templates SET body = 'T = total trials made: {trials} of {trials_held} · A3 = practices attended in the last {weeks} weeks: {recent} of {recent_of}', updated_at = now()
 WHERE kind = 'roster_sheet' AND tier = 'board_chip_figures_tip';
INSERT INTO schema_migrations (filename) VALUES ('3116-figures-attendance-label-a3.sql') ON CONFLICT DO NOTHING;
COMMIT;
