-- 🥁 Supporters press-release poster (mig 5311): "Long before soccer academies, Lighthouse was one" (James 12/03 "Lh
-- was the original model of the soccer academy").  Worded to what frontend/exhibit/lighthouse-history.html
-- documents — Kensington's youth pipeline since 1893, five McGuire Cups (the national U-19 title today's academies
-- play for), players on to the pros, Olympics and Hall of Fame.  Card regenerated (generate-supporters-release.js).
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Professional teams called it home. Seven members of the United States National Soccer Hall of Fame grew up on it.',
  'Professional teams called it home. Long before soccer academies, Lighthouse was one: seven members of the United States National Soccer Hall of Fame grew up on it.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
