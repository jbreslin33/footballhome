-- 5371 (2026-12-04) — Erika Deetjen (22817, Women's 1895 player + new youth coach, mig 4402) onto the 🎓
-- onboarding path, volunteer track (owner 12/04 "add erika to onboarding"). She starts as a volunteer coach;
-- the paid steps show to her as next. No steps ticked.
INSERT INTO person_onboarding (person_id, track)
SELECT 22817, 'volunteer' WHERE EXISTS (SELECT 1 FROM persons WHERE id = 22817)
ON CONFLICT (person_id) DO NOTHING;
