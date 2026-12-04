-- 5369 — 🧑‍🏫 Coach intro: short, all about picking slots.
-- Owner 12/04: "the coach intro is too long. we need to focus on them picking a slot(s). we can say the app has a
-- todo for getting onboarded right?" — yes: once on the path (person_onboarding, mig 1526) every onboarding step
-- shows in the app as an outstanding item with its upload link, so the step lists come out of the text.
-- Same row as mig 5357 (lead_coach_interest / all); {volunteer_steps}/{paid_steps} simply unused now.
BEGIN;

UPDATE message_templates
   SET body = $b$Hi {first} — thanks for wanting to coach with Lighthouse 1893!

Which of these weekly youth practices can you commit to?
{coach_slots}

Just reply with the numbers (e.g. "1, 4").

You start right away as a volunteer. Your onboarding to get paid shows up as a to-do list in the app, with a link for each step.
— {coachFirst}$b$
 WHERE kind = 'lead_coach_interest' AND tier = 'all';

COMMIT;
