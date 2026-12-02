-- 🥁 Supporters: two more proposed ads; "Every generation" goes to the top of 📝 Proposed (drafts list newest first).
--   generations  EVERY GENERATION SINCE 1893 KEPT THIS CLUB GOING. — then and now: the same field, sepia 1952 on the
--                left, tonight in colour on the right; years as a scarf, "2027: YOU" (James 12/01 "every generation
--                since 1893 kept this club going. --i like that. lets put that on a top one and keep the others but push
--                down. also i like the theme of it happend here. the grapich and text on grapic nneds to catch").
--   forming      NOW FORMING. A PHILADELPHIA SUPPORTERS' GROUP — the group is the news, the club is the old one
--                (James 12/01 "should we be NEW SOCCER CLUB Supporters goupr forming?" · "in PHILADELPHIA?").
-- Cards: scripts/generate-imagine-ad.js (generations) and scripts/generate-keepers-badge.js (forming).
BEGIN;

INSERT INTO ad_drafts (key, name, status, image_url, audience, daily_budget_usd, cta, project_code, created_at) VALUES
('supporters-forming', 'Supporters — Now Forming (Philadelphia)', 'draft', '/images/posts/supporters-forming-ad.png',
 'The 13 neighbourhood ZIPs · ages 21 and up · broad · the news angle', 3, 'SIGN_UP', 'supporters', now() - interval '1 minute'),
('supporters-generations', 'Supporters — Every Generation Since 1893 (then and now)', 'draft', '/images/posts/supporters-generations-ad.png',
 'The 13 neighbourhood ZIPs · ages 21 and up · broad · the legacy story, the lead shot', 3, 'SIGN_UP', 'supporters', now());

INSERT INTO message_templates (category, label, kind, tier, body, is_active, sort_order, client_side, is_public) VALUES
('Marketing', 'Meta ad caption — supporters, "Every generation since 1893."', 'meta_ad_caption', 'supporters-generations',
'Every generation since 1893 kept this club going.

It happened here, at Front & Erie. Manchester United played on this field in 1952. The Uhrik Truckers, champions of the American Soccer League, made it their home. Lighthouse won five national junior titles here, and its players went on to the Olympics, the World Cup and the National Soccer Hall of Fame.

Now it''s your turn. Lighthouse is starting a supporters'' group, and what it turns into is up to the people who show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 0, true, false),

('Marketing', 'Meta ad caption — supporters, "Now forming."', 'meta_ad_caption', 'supporters-forming',
'Now forming: a supporters'' group in Philadelphia.

Not for a new club. For the oldest one. Lighthouse has played soccer on Erie Ave since 1893, America''s oldest active club, and Manchester United played on its field in 1952.

The group starts from scratch, so the people who show up decide everything: the name, the songs, what it does.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 7, true, false);

INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order, client_side, is_public)
SELECT m.category, m.label || ' (' || k.key || ')', m.kind, k.key, m.subject, m.body, true, m.sort_order, m.client_side, m.is_public
  FROM message_templates m
 CROSS JOIN (VALUES ('supporters-generations'), ('supporters-forming')) AS k(key)
 WHERE m.tier = 'supporters' AND m.kind IN ('meta_context_card', 'meta_thank_you') AND m.is_active;

COMMIT;
