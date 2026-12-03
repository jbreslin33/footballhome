-- 🥁 Supporters "It always starts with a few people.": "sing" out of what supporters do (James 12/03 "sing leave
-- out?").  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'What supporters do: stand together and sing, make',
  'What supporters do: stand together, make')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
