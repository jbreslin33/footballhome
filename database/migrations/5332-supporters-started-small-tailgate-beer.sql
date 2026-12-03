-- 🥁 Supporters "It always starts with a few people.": "Some just like to tailgate with the other supporters, have a
-- beer and some food, and cheer on their city." (James 12/03 "some just like to tailgate and have a beer and food
-- locally and support thier city/netiborohood?" · "tailgate with the other supporters").  Beer in the copy: the
-- draft's audience is already 21+.  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Some tailgate before every home game.',
  'Some just like to tailgate with the other supporters, have a beer and some food, and cheer on their city.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
