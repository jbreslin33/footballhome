-- 🥁 Supporters "A club is its people." (mig 5306): not a museum piece (James 12/03 "lh is 129 yhears old but it is
-- not a museum piece. Its land has hosted pro teams and Man united. It has raised on its land 7 us soccer hall of
-- famers etc.  it is a living breathing club of people").  Caption rewritten; card regenerated
-- (generate-imagine-ad.js --only=supporters-people-ad.png: "129 YEARS OLD · NOT A MUSEUM PIECE").
BEGIN;

UPDATE message_templates SET body =
'A club is its people.

Lighthouse is 129 years old, but it isn''t a museum piece. Its field has hosted professional teams and Manchester United. Seven members of the National Soccer Hall of Fame grew up playing on its ground. And it''s still playing, every week: a living, breathing club of people.

Every club has good times and hard times. What makes the difference is the people: the players, the families, the neighbours on the touchline, every generation.

Now Lighthouse is starting a supporters'' group, and we''re looking for people who want to be part of something special. There''s nothing to buy and nothing you need to know. What it becomes is up to the people who show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.'
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-people';

COMMIT;
