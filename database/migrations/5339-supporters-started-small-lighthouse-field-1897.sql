-- 🥁 Supporters "It always starts with a few people.": the close names the place plainly — "The next one starts at
-- Lighthouse Field: 15 acres in the heart of Philadelphia, home to soccer since 1897." (James 12/03 "maybe we go as
-- far as mentioning lh land and brief history. but we wojuld need tobe careful to not brag" · "15 acre Ligthouse
-- Field in the heart of philadlephia?" · "soccer started there 1897"; club 1893, soccer 1897).  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'The next one starts in the heart of Philadelphia, at historic Lighthouse Field.',
  'The next one starts at Lighthouse Field: 15 acres in the heart of Philadelphia, home to soccer since 1897.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
