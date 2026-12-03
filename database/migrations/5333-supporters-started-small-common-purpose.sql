-- 🥁 Supporters "It always starts with a few people.": the tailgate line gets its common purpose — "Some just like to
-- tailgate with the other supporters over a beer and some food, all behind the same thing: their club, their
-- neighbourhood, their city." (James 12/03 "tailage with the other suppportsr at a commom purpuse suppporting thie
-- club/neigborhood/city").  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Some just like to tailgate with the other supporters, have a beer and some food, and cheer on their city.',
  'Some just like to tailgate with the other supporters over a beer and some food, all behind the same thing: their club, their neighbourhood, their city.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
