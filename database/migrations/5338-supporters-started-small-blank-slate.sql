-- 🥁 Supporters "It always starts with a few people.": Lighthouse is a blank slate (James 12/03 "i think we leave out
-- the some members and some groups. i think we do all the work with the other groups so that lh is blank slate" ·
-- "we don't define lh").  The "Some members … Some do all of it." paragraph is gone — the six stories show what
-- groups do; the common thread rides on the amateur line.  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(regexp_replace(body,
  E'Some members make the flags and banners\\.[^\\n]*\\n\\n', ''),
  'None of them waited for a crowd.',
  'None of them waited for a crowd. Each one gave its city something it didn''t have before.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
