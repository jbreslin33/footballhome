-- 🥁 Supporters: a new proposed ad, "It always starts with a few people." — the light off Lighthouse and on how normal
-- this is (James 12/03 "i think we give examples of the other supporters grpous and how they formed to show this is
-- very possible? then show that we will meet at lighthouse ?" · "put the light off lh. and on that is normal" ·
-- "make a new ad" · "there has to be more examples" · "we can take the best ones" · "the dutch guard for kingston ?").
-- Five checked examples (sources in scripts/generate-supporters-started-small.js): American Outlaws, Timbers Army,
-- Sons of Ben, Dutch Guard (Kingston Stockade FC), Chattanooga FC.  No count of US supporters' groups exists in any
-- source, so "at every level of American soccer", never a number.  FH draft only, same first-meeting form.
BEGIN;

INSERT INTO ad_drafts (key, name, status, image_url, audience, daily_budget_usd, cta, project_code, created_at) VALUES
('supporters-started-small', 'Supporters — It Always Starts With a Few People (it''s been done)', 'draft', '/images/posts/supporters-started-small-ad.png',
 'The 13 neighbourhood ZIPs · ages 21–45 · interests: Philadelphia Union, Premier League, Liga MX · soccer fans who know what a supporters'' group is', 3, 'SIGN_UP', 'supporters', now());

INSERT INTO message_templates (category, label, kind, tier, body, is_active, sort_order, client_side, is_public) VALUES
('Marketing', 'Meta ad caption — supporters, "It always starts with a few people."', 'meta_ad_caption', 'supporters-started-small',
'It always starts with a few people.

Lincoln, Nebraska, 2007. Two friends started the American Outlaws. About 50 fans took the first bus trip. Today they have more than 20,000 members.

Portland, 2001. Eight fans started standing together in section 107. Today the Timbers Army fills the north end.

Philadelphia, 2007. Three fans started the Sons of Ben before there was a team to support. A year later, Major League Soccer gave Philadelphia a club.

Kingston, New York, 2016. The Dutch Guard formed before Kingston Stockade FC played a single game. Now they tailgate every home match and follow the team on the road.

Chattanooga, 2009. A group of friends started an amateur club. Today more than 3,000 fans own it, and this year it won a professional title.

Supporters'' groups stand behind clubs at every level of American soccer. None of them waited for a crowd.

The next one starts in Kensington, at Lighthouse.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, 199 E Erie Ave. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 10, true, false);

INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order, client_side, is_public)
SELECT m.category, m.label || ' (supporters-started-small)', m.kind, 'supporters-started-small', m.subject, m.body, true, m.sort_order, m.client_side, m.is_public
  FROM message_templates m
 WHERE m.tier = 'supporters' AND m.kind IN ('meta_context_card', 'meta_thank_you') AND m.is_active;

COMMIT;
