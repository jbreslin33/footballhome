-- 🥁 Supporters "It always starts with a few people.": amateur, or amateur-then-pro, ONLY (James 12/03 "we need to
-- focus on the ones that are amateur or started when club was at amature level and then went pro(these are the best
-- stoires imo").  Portland (already pro in 2001) and Sons of Ben (no club) out; Asheville City SC and Annapolis
-- Blues in.  Sources in scripts/generate-supporters-started-small.js.  Card regenerated.
BEGIN;

UPDATE message_templates SET body =
'It always starts with a few people.

Chattanooga, 2009. Friends started an amateur club. Today more than 3,000 fans own it, it plays professionally, and this year it won a professional title.

Detroit, 2012. Two brothers started the Northern Guard in a new amateur club''s first month. In 2016 fans put in $741,250 to restore an old stadium, and 7,410 came to the first game. Today the club is professional.

Kingston, New York, 2016. The Dutch Guard formed before Kingston Stockade FC played a game. Now they tailgate every home match and follow the team on the road.

Asheville, 2017. A group of high school friends started a club in an amateur league. In 2025 it beat a professional team in the U.S. Open Cup.

Vermont, 2022. A supporters'' group started as a joke between a fan and the club''s founder. More than 1,000 fans came to the first home game.

Annapolis, 2023. A new amateur club''s first home game drew 8,368 fans. In 2025 it averaged more than 8,700, more than any team in the professional third division.

Every one of them started at the amateur level. None of them waited for a crowd.

The next one starts in Kensington, at Lighthouse.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, 199 E Erie Ave. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.'
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
