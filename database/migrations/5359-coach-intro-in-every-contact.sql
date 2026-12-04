-- 5359 — 🧑‍🏫 Coach intro in EVERY 📇 contact popup, not just lead cards.
-- Owner 12/04: "not just leads but players parents. right? so it should be a radio button option".
-- SectionContact.messages() offers it on every player/parent card (men, women, boys, girls: youth goes to the
-- parent); #leads keeps it on lead cards. Same words as mig 5357 (lead_coach_interest / all), slots + steps from
-- GET /api/leads/coach-copy (weekday youth sessions, mig 5358). This row is the option's label everywhere.
BEGIN;

INSERT INTO message_templates (category, label, kind, tier, client_side, body)
SELECT 'Contact', '📇 Contact: coach intro message label', 'contact_popup', 'msg_coach_intro', true, '🧑‍🏫 Coach intro'
WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'contact_popup' AND tier = 'msg_coach_intro');

COMMIT;
