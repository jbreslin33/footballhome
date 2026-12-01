-- 5236 — 📝 A team's registration link, sent from its #teams header to anyone.
-- Owner 12/01: "i thought there was link on u14 girls team or button to send to contact" (after mig 5235 put the
-- ❄️ U14 Girls winter registration message on every youth card's 📇 popup — but the people to send it to are
-- girls not in Football Home yet).
--   teams.registration_template_id → the registration message (message_templates) the team's column header offers
--   as 📝 <label>: the 📇 popup with no person picked — 💬 text opens your texting app to pick the contact, ✉ opens
--   Gmail with no To, 📋 copies. The link is filled server-side; not public (only signed-in boards carry it).
--   ❄️ U14 Girls Travel Winter (978) → ❄️ U14 Girls winter registration.
BEGIN;

ALTER TABLE teams ADD COLUMN IF NOT EXISTS registration_template_id bigint REFERENCES message_templates(id) ON DELETE SET NULL;

UPDATE teams t SET registration_template_id = m.id
  FROM message_templates m
 WHERE t.name = 'U14 Girls Travel Winter' AND t.is_active
   AND m.kind = 'registration' AND m.label = '❄️ U14 Girls winter registration'
   AND t.registration_template_id IS NULL;

-- Popup words for a send with no person picked (contact_popup copy, MessageCopy).
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'Contact', v.label, 'contact_popup', v.tier, v.body, true, v.so
  FROM (VALUES ('Contact popup: team registration button', 'reg_button', '📝 Send registration', 990),
               ('Contact popup: recipient picked in your phone', 'anyone_name', 'anyone — pick them in your texting app or Gmail', 991),
               ('Contact popup: title for a send to anyone', 'anyone_title', '📝 Send to anyone', 992)) v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates x WHERE x.kind = 'contact_popup' AND x.tier = v.tier);

INSERT INTO schema_migrations (filename) VALUES ('5236-team-registration-button.sql') ON CONFLICT DO NOTHING;
COMMIT;
