-- 🥁 Supporters "It always starts with a few people.": the close — "The next one starts in the heart of Philadelphia,
-- at historic Lighthouse Field." (James 12/03 "the next one starts in the center of philadelphia at the Historic
-- Lighthosue Field" · "heart of").  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'The next one starts in Kensington, at Lighthouse.',
  'The next one starts in the heart of Philadelphia, at historic Lighthouse Field.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
