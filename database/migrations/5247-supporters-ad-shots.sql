-- 🥁 Supporters: four more proposed ads to pick from, beside the two in Meta (James 12/01: "still t hough need both
-- ads and maybe more as proposasl so we can pick best one" · "so maybe take a bunch of shots lol").
-- Each shot = one audience + one angle (who we're after, 12/01):
--   here-before  IT HAPPENED HERE.   old Kensington families + Lighthouse alumni, 40–70, Facebook — the legacy
--   your-end     YOUR END.           soccer fans who live close — standing behind the goal, singing, building it
--   saturday     SATURDAY NIGHT.     neighbourhood newcomers — a local thing to do, meet people
--   your-turn    1893. YOUR TURN.    broad, the short version — every generation kept it going
-- FH drafts (📝 Proposed, "Draft, not in Meta yet"); the picked ones get a create-ad.js key and are built PAUSED with
-- the first-meeting form (1453324103082877).  Cards: scripts/generate-imagine-ad.js (match-night scene) and
-- scripts/generate-keepers-badge.js (lighthouse).  No group name anywhere (mig 5245).
BEGIN;

INSERT INTO ad_drafts (key, name, status, image_url, audience, daily_budget_usd, cta, project_code) VALUES
('supporters-here-before', 'Supporters — It Happened Here (legacy)', 'draft', '/images/posts/supporters-here-before-ad.png',
 'Homes within 5 miles of Front & Erie (Kensington, Port Richmond, Fishtown, Bridesburg, Frankford, Juniata, Mayfair) · ages 40–70 · Facebook first · old Kensington families and Lighthouse alumni', 3, 'SIGN_UP', 'supporters'),
('supporters-your-end', 'Supporters — Your End (soccer fans)', 'draft', '/images/posts/supporters-your-end-ad.png',
 'The 13 neighbourhood ZIPs · ages 21–40 · interests: Philadelphia Union, Premier League, Liga MX, US Open Cup · soccer fans who live close', 3, 'SIGN_UP', 'supporters'),
('supporters-saturday', 'Supporters — Saturday Night (newcomers)', 'draft', '/images/posts/supporters-saturday-ad.png',
 'The 13 neighbourhood ZIPs · ages 24–38 · no interest filter · new to the neighbourhood, looking for a local thing', 3, 'SIGN_UP', 'supporters'),
('supporters-your-turn', 'Supporters — 1893. Your Turn. (short)', 'draft', '/images/posts/supporters-your-turn-ad.png',
 'The 13 neighbourhood ZIPs · ages 21–55 · broad · the short version', 3, 'SIGN_UP', 'supporters');

INSERT INTO message_templates (category, label, kind, tier, body, is_active, sort_order, client_side, is_public) VALUES
('Marketing', 'Meta ad caption — supporters, "It happened here."', 'meta_ad_caption', 'supporters-here-before',
'It happened here.

Front & Erie. Manchester United played on this field in 1952. The Uhrik Truckers, champions of the American Soccer League, made it their home. Lighthouse won five national junior titles here, and its players went on to the Olympics, the World Cup and the National Soccer Hall of Fame.

If your family is from Kensington, Port Richmond or Fishtown, someone you know may have played here, or stood on the touchline.

Lighthouse is still playing, 1893 to now. Now it''s starting a supporters'' group to carry it on.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 3, true, false),

('Marketing', 'Meta ad caption — supporters, "Your end."', 'meta_ad_caption', 'supporters-your-end',
'Your end.

Not 40 rows up. Right behind the goal, standing, singing, close enough to hear the players.

Lighthouse has played soccer on Erie Ave since 1893, America''s oldest active club. No billionaire owner, no stadium: a neighbourhood club. Now it''s starting a supporters'' group, and what it turns into is up to the people who show up: the songs, the flags, the name, all of it.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 4, true, false),

('Marketing', 'Meta ad caption — supporters, "Saturday night."', 'meta_ad_caption', 'supporters-saturday',
'Saturday night. Your local club.

There''s a soccer club on Erie Ave that''s been playing since 1893, older than the Eagles. Now it''s starting a supporters'' group: neighbours, a game on, and a say in what it becomes.

You don''t have to know the offside rule. You just have to show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 5, true, false),

('Marketing', 'Meta ad caption — supporters, "1893. Your turn."', 'meta_ad_caption', 'supporters-your-turn',
'1893. Your turn.

Lighthouse has played soccer on Erie Ave for 133 years. Every generation kept it going. Now it''s yours: a supporters'' group starts here.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 6, true, false);

-- The drafts show the whole flow: the first-meeting form's card + thank-you (same form for every shot).
INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order, client_side, is_public)
SELECT m.category, m.label || ' (' || k.key || ')', m.kind, k.key, m.subject, m.body, true, m.sort_order, m.client_side, m.is_public
  FROM message_templates m
 CROSS JOIN (VALUES ('supporters-here-before'), ('supporters-your-end'), ('supporters-saturday'), ('supporters-your-turn')) AS k(key)
 WHERE m.tier = 'supporters' AND m.kind IN ('meta_context_card', 'meta_thank_you') AND m.is_active;

COMMIT;
