-- 5396 (2026-12-05) — 🙋 The status band's button for a volunteer by job
-- (mig 5395: Physio / Streaming / coaches set on the ⋯ sheet), beside
-- "🙋 Volunteer ›" (offer) and "🙋 My volunteer slots ›" (a #my pick).
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side)
SELECT 'Event Center', 'Status band — volunteer button, by job (mig 5395)', 'event_center', 'act_volunteer_job',
       '🙋 My volunteer job ›', 1398, true
 WHERE NOT EXISTS (SELECT 1 FROM message_templates t
                    WHERE t.kind = 'event_center' AND t.tier = 'act_volunteer_job' AND t.is_active);
COMMIT;
