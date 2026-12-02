-- 🥁 The supporters' first-meeting lead form (Meta 1453324103082877, built 12/01 by create-ad.js supporters
-- --form-only after mig 5245 dropped the group name) → the same 'Lighthouse Keepers' #leads column as the old form.
BEGIN;
INSERT INTO lead_form_funnels (form_id, label) VALUES ('1453324103082877', 'Lighthouse Keepers')
ON CONFLICT (form_id) DO UPDATE SET label = EXCLUDED.label;
COMMIT;
