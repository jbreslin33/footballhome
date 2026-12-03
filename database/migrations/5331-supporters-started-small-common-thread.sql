-- 🥁 Supporters "It always starts with a few people.": the common thread — "What they have in common: each one gave its
-- city something it didn't have before." (James 12/03 "what they all have in common is to add culture to their
-- city/neighboorhoood"; said plainly, no "culture").  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Some give back to their neighbourhood. Some do all of it.',
  'Some give back to their neighbourhood. Some do all of it. What they have in common: each one gave its city something it didn''t have before.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
