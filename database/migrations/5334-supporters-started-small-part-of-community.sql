-- 🥁 Supporters "It always starts with a few people.": "…and be part of the community behind their club and their
-- city." (James 12/03 "be part of the communtiyt"; neighbourhood stays in the next sentence).  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Some just like to tailgate with the other supporters over a beer and some food, all behind the same thing: their club, their neighbourhood, their city.',
  'Some just like to tailgate with the other supporters, have a beer and some food, and be part of the community behind their club and their city.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
