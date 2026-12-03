-- 🥁 Supporters "It always starts with a few people.": "Some of the things supporters do:" (James 12/03 "Some of the
-- things supporters do") — a few examples, not the whole list.  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body, 'What supporters do: stand together', 'Some of the things supporters do: stand together')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
