-- 🥁 Supporters "It always starts with a few people.": a seventh story, at home — "Philadelphia, 1932. Old Lighthouse
-- boys formed the Old Timers' Association. They sold candy and Christmas cards to send kids to camp and build a
-- clubhouse at the field. Some of the same men went on to help found the National Soccer Hall of Fame." (James 12/03
-- "do we mention lh old timers? the first supporters group? and the founding date and some of what they did?" ·
-- "yes put it on").  Basis: frontend/exhibit/lighthouse-history.html (club records: founded April 8, 1932; candy /
-- Christmas card sales; camp fund; Field Club House Fund; NSHOF 1950 via the Philadelphia Old-Timers Soccer
-- Association).  Not called a supporters' group — it was the alumni body.  Card regenerated (header "ACROSS THE USA").
BEGIN;

UPDATE message_templates SET body = replace(body,
  'more than any team in the professional third division.',
  'more than any team in the professional third division.

Philadelphia, 1932. Old Lighthouse boys formed the Old Timers'' Association. They sold candy and Christmas cards to send kids to camp and build a clubhouse at the field. Some of the same men went on to help found the National Soccer Hall of Fame.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
