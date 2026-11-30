-- 5142 — The flyer goes in the Gmail draft as a link, not an attachment (owner 2026-11-30
-- "why not link to pic?"). Open Gmail uploads the rendered PNG to club_files as a public
-- file and fills {link} = its /api/files/dl/<id>/<name> URL; nothing to attach by hand.
BEGIN;

UPDATE message_templates
   SET body = E'Hi {first},\n\nHere is our youth soccer flyer for schools: boys and girls, Pre-K through 12th grade, every level welcome.\n\n{link}\n\nCould you print some and hand them out at the schools? The QR codes go straight to Boys Club and Girls Club registration.\n\nThanks!\n{sender}',
       label = 'Flyer email: school handout ({first}, {link}, {sender})'
 WHERE kind = 'flyer_email' AND tier = 'youth-schools';

UPDATE message_templates SET body = 'Email this flyer from Gmail: the draft carries a link to the flyer picture'
 WHERE kind = 'flyer_ui' AND tier = 'email_head';
UPDATE message_templates SET body = '✅ Gmail opened with the flyer link'
 WHERE kind = 'flyer_ui' AND tier = 'email_sent';

COMMIT;
