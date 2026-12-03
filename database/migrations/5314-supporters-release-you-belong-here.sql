-- 🥁 Supporters press-release poster (mig 5311): "Now it's your turn. You belong here." (James 12/03 "its your turn
-- and you belong here?").  Card regenerated (generate-supporters-release.js).
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Now it''s your turn. Lighthouse is starting',
  'Now it''s your turn. You belong here. Lighthouse is starting')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
