-- 🥁 Supporters press-release poster: the place, sized (James 12/03 "its a 15 acre sports complex on....and an indoor
-- sports complex on 141 West ....in Kensington").  Street numbers stay in the meeting line.  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'It''s a field on Erie Avenue and a building on Somerset Street, where people box',
  'It''s a 15-acre sports complex on Erie Avenue and an indoor one on West Somerset Street, in Kensington, where people box')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
