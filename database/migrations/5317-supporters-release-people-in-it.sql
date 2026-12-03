-- 🥁 Supporters press-release poster: "what it becomes is up to the people in it" (James 12/03 "up to the people in
-- it"), not "the people who come".  Card regenerated (generate-supporters-release.js).
BEGIN;

UPDATE message_templates SET body = replace(body,
  'what it becomes is up to the people who come.',
  'what it becomes is up to the people in it.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
