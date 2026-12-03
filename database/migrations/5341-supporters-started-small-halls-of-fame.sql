-- 🥁 Supporters "It always starts with a few people.": the Old Timers — "Some of the same men went on to create the
-- state and national soccer halls of fame." (James 12/03 "went on to create the state and us soccer national hall of
-- fame"; exhibit: "Lighthouse founds the State and National Soccer Hall of Fames").  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Some of the same men went on to help found the National Soccer Hall of Fame.',
  'Some of the same men went on to create the state and national soccer halls of fame.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
