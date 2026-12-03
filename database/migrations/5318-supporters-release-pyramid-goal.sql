-- 🥁 Supporters press-release poster: third and last goal, the pyramid (James 12/03 "goal to add. Continue to get the
-- Mens & Womens 1st teams promoted up the us soccer pyramid. (maybe leave it there?)").  Three goals, the climb
-- first and the children of Philadelphia last.  Card regenerated (generate-supporters-release.js).
BEGIN;

UPDATE message_templates SET body = replace(body,
  'The goals: host a professional team at Lighthouse Field in the U.S. Open Cup, and build',
  'The goals: keep moving the men''s and women''s first teams up the U.S. soccer pyramid, host a professional team at Lighthouse Field in the U.S. Open Cup, and build')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
