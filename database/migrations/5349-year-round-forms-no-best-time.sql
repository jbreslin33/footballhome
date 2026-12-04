-- 5349 — 📣 Year-round lead forms lose "Best time for a coach to reach you?".
-- Owner 12/04: "wait we have a best time to reach? but we ahve auto text set lol. should we remove that field from
-- all ads" · "yes swap all three now".  Every lead answered it (Meta can't make a question optional) and nothing
-- read the answer: the auto-text goes out at once.  A Meta form can't be edited, so each of the three live
-- year-round ads gets a new form (name / email / phone) via create-ad.js --form-only + swap-year-round-creative.js
-- --form; the old forms are archived.  The new forms file into the same #leads funnels as the old ones.
--   Youth intro-card title: Meta caps it at 60 characters; the K–10 wording of mig 1351 (67) never reached the
--   live form (it still said K–9), so it is shortened to fit — the ages stay in the caption.
BEGIN;

UPDATE message_templates SET subject = 'Lighthouse Youth Soccer — Boys & Girls, Grades K–10'
 WHERE kind = 'meta_context_card' AND tier = 'youth-year-round';

INSERT INTO lead_form_funnels (form_id, label)
SELECT v.new_id, f.label
  FROM (VALUES ('1148117477827143', '1104907468985240'),
               ('1690675415738382', '2156338988574123'),
               ('3144400655753749', '1105264069085795')) AS v(new_id, old_id)
  JOIN lead_form_funnels f ON f.form_id = v.old_id
ON CONFLICT (form_id) DO NOTHING;

COMMIT;
