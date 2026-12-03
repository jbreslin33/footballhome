-- 🥁 Supporters "It always starts with a few people.": amateur level first, all USA (James 12/03 "there has to be
-- more." · "in the usa" · "especially at amateru level").  American Outlaws out; Detroit (Northern Guard, a new
-- amateur club's first month, 2012) and Vermont (Vermont Green, USL League Two, 2022) in.  Sources in
-- scripts/generate-supporters-started-small.js.  Card regenerated.
BEGIN;

UPDATE message_templates SET body =
'It always starts with a few people.

Portland, 2001. Eight fans stood together in section 107. Today the Timbers Army fills the north end.

Philadelphia, 2007. Three fans started the Sons of Ben before there was a team. A year later, Major League Soccer gave Philadelphia a club.

Detroit, 2012. Two brothers started the Northern Guard in a new amateur club''s first month, before it even had a roster.

Kingston, New York, 2016. The Dutch Guard formed before Kingston Stockade FC played a game. Now they tailgate every home match and follow the team on the road.

Vermont, 2022. A supporters'' group started as a joke between a fan and the club''s founder. More than 1,000 fans came to the first home game.

Chattanooga, 2009. Friends started an amateur club. Today more than 3,000 fans own it, and this year it won a professional title.

Supporters'' groups stand behind clubs at every level of American soccer, amateur clubs included. None of them waited for a crowd.

The next one starts in Kensington, at Lighthouse.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, 199 E Erie Ave. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.'
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
