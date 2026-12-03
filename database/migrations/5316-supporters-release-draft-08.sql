-- 🥁 Supporters press-release poster → draft 08 (James 12/03 "put it on the card"), crafted read-through by
-- read-through like the Brian Breslin eulogy (drafts 01–08 in docs/supporters-poster-drafts/): the place (a field on
-- Erie Avenue, a building on Somerset Street), "always thought big and did big things", former members who came
-- back and cried, the goals (host a pro team at Lighthouse Field in the U.S. Open Cup; a first-class youth academy
-- for the children of Philadelphia), the carrying, "belongs to the people of Philadelphia, whoever they are" (no
-- comparison with heritage clubs or clubs without their own ground).  Card now 1080×1350 (4:5).
BEGIN;

UPDATE message_templates SET body =
'Lighthouse has been here for 133 years. It''s been waiting for you.

It''s a field on Erie Avenue and a building on Somerset Street, where people box, play basketball, train in jiu-jitsu and play soccer.

Lighthouse always thought big and did big things. Manchester United played on that field. Long before soccer academies, Lighthouse was one: seven members of the United States National Soccer Hall of Fame grew up there.

Former members have come back and cried to find it still here.

Lighthouse still thinks big. The goals: host a professional team at Lighthouse Field in the U.S. Open Cup, and build a first-class youth academy for the children of Philadelphia.

The people who built Lighthouse knew they were only carrying it for a while, and so do the people building it today. Through good times and hard times, each generation carried it, then handed it on.

It belongs to the people of Philadelphia, whoever they are and wherever they come from. Now it''s your turn. You belong here. Lighthouse is starting a supporters'' group, and what it becomes is up to the people who come.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, 199 E Erie Ave. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.'
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

UPDATE ad_drafts SET name = 'Supporters — Press Release (133 years, waiting for you)' WHERE key = 'supporters-release';

COMMIT;
