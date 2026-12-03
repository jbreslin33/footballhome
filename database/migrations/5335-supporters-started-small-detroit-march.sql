-- 🥁 Supporters "It always starts with a few people.": Detroit — "…and before every home game they march to the stadium
-- together." (James 12/03 "detroit. they walk to the games together right?"; Northern Guard match-day page + SI 2021:
-- the march from the pre-match bar to Keyworth, about half a mile).  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'came to the first game. Today the club is professional.',
  'came to the first game. Today the club is professional, and before every home game they march to the stadium together.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
