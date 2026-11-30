-- 5141 — ✉️ Email on #flyers opens Gmail instead of mailing from FH (owner 2026-11-30:
-- "i didn't want the flyers sent from fh. i wanted it to open gmail lol").
-- The button now downloads the PNG and opens a Gmail compose to the ticked people with
-- the flyer_email words filled in; you attach the PNG and send it yourself. Nothing is
-- mailed by the server any more (POST /api/flyer-email removed). The words render in
-- the browser, so the flyer_email rows become client_side.
BEGIN;

UPDATE message_templates SET client_side = true WHERE kind = 'flyer_email';

UPDATE message_templates SET body = 'Email this flyer from Gmail: the PNG downloads, attach it to the draft'
 WHERE kind = 'flyer_ui' AND tier = 'email_head';
UPDATE message_templates SET body = '✉️ Open Gmail to {n}', label = 'Flyer email panel: open Gmail button ({n})'
 WHERE kind = 'flyer_ui' AND tier = 'email_send';
UPDATE message_templates SET body = 'Preparing…'
 WHERE kind = 'flyer_ui' AND tier = 'email_busy';
UPDATE message_templates SET body = '✅ Gmail opened, attach the downloaded PNG', label = 'Flyer email panel: Gmail opened'
 WHERE kind = 'flyer_ui' AND tier = 'email_sent';

COMMIT;
