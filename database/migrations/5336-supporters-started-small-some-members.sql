-- 🥁 Supporters "It always starts with a few people.": "Some members make the flags and banners." (James 12/03 "Some
-- members not some groups"); the common thread then names "the groups".  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(replace(body,
  'Some groups make the flags and banners.', 'Some members make the flags and banners.'),
  'What they have in common: each one gave its city', 'What the groups have in common: each one gave its city')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
