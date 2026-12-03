-- 🥁 Supporters "It always starts with a few people.": "Some like to tailgate…" — no "just" (James 12/03 "Some members
-- like to tailgate etc").  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body, 'Some just like to tailgate', 'Some like to tailgate')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
