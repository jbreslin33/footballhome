-- 🥁 The supporters' ad is built in Meta, PAUSED (11/30): campaign 120250680643120390, ad set 120250680643470390,
-- ad 120250680645550390, lead form 1181995374216626 — the still (the video upload was refused by Meta for this
-- app: "(#1) An unknown error has occurred", even the start phase).
--   lead_form_funnels: the form → 'Lighthouse Keepers' — its leads land in that #leads column and get the
--     automatic first text (fh_lead_first_text reads the tier 'Lighthouse Keepers', mig 4154).
--   ad_drafts: the FH draft filed (archived) — the Meta ad itself now sits under #ad-preview → Proposed.
BEGIN;
INSERT INTO lead_form_funnels (form_id, label) VALUES ('1181995374216626', 'Lighthouse Keepers')
ON CONFLICT DO NOTHING;
UPDATE ad_drafts SET status = 'archived', updated_at = now() WHERE key = 'supporters';
INSERT INTO ad_state_changes (draft_id, to_state)
SELECT id, 'archived' FROM ad_drafts WHERE key = 'supporters';
COMMIT;
