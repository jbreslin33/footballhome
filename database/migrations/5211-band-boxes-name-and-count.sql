-- 5211 — 🚦 band boxes: a name and a count, nothing else (the box itself opens).
--
-- Owner 2026-12-01 (after the ✅ to-do boxes went title-only, mig 5210): "Onboarding should just say
-- Onboarding and a Number in (x). same with new leads. Safesport just Safesport not required".
-- Names lists moved into the panels the box opens; 👋 Welcome and 💵 Prorate follow the same rule.
BEGIN;

UPDATE message_templates SET body = '⛔ {list}'
 WHERE kind = 'event_center' AND tier = 'seg_onboarding';
UPDATE message_templates SET body = '🆕 Onboarding ({left})'
 WHERE kind = 'event_center' AND tier = 'seg_new_members';
UPDATE message_templates SET body = '🆕 Onboarding ✓'
 WHERE kind = 'event_center' AND tier = 'seg_new_members_ok';
UPDATE message_templates SET body = '🎯 New leads ({n})'
 WHERE kind = 'event_center' AND tier = 'seg_leads_new';
UPDATE message_templates SET body = '👋 Welcome ({n})'
 WHERE kind = 'event_center' AND tier = 'seg_welcome_owed';
UPDATE message_templates SET body = '💵 Prorate ({n})'
 WHERE kind = 'event_center' AND tier = 'seg_prorate_owed';

COMMIT;
