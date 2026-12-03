-- 🥁 Supporters: the press-release poster, and 133 years everywhere (James 12/03: "do we herald those that came
-- before then make call to acton?" · "i think this needs to be press release type thing. a poster type thing
-- right?" · "we need to craft the message to max effect" · "i think lh does not need fancy graphics" · "yes 133
-- lol" · "United States National...").
--   supporters-release  words on paper: FOR IMMEDIATE RELEASE · "Lighthouse has been here for 133 years. It's been
--                       waiting for you." → Man United, pro teams, 7 US National Soccer Hall of Famers → good times
--                       and hard times, people who showed up → Now it's your turn → first meeting; crest signs it.
--                       Card: scripts/generate-supporters-release.js.  FH draft only, same first-meeting form.
--   supporters-people   129 → 133 years (crest says EST 1893; card regenerated, generate-imagine-ad.js --only).
BEGIN;

INSERT INTO ad_drafts (key, name, status, image_url, audience, daily_budget_usd, cta, project_code, created_at) VALUES
('supporters-release', 'Supporters — Press Release (133 years, waiting for you)', 'draft', '/images/posts/supporters-release-ad.png',
 'The 13 neighbourhood ZIPs · ages 21 and up · broad · the statement, words on paper', 3, 'SIGN_UP', 'supporters', now());

INSERT INTO message_templates (category, label, kind, tier, body, is_active, sort_order, client_side, is_public) VALUES
('Marketing', 'Meta ad caption — supporters, "It''s been waiting for you."', 'meta_ad_caption', 'supporters-release',
'Lighthouse has been here for 133 years. It''s been waiting for you.

Manchester United played on this field. Professional teams called it home. Seven members of the United States National Soccer Hall of Fame grew up on it.

Every club has good times and hard times. Lighthouse came through all of them for one reason: people who showed up.

Now it''s your turn. Lighthouse is starting a supporters'' group, and what it becomes is up to the people who come.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 9, true, false);

INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order, client_side, is_public)
SELECT m.category, m.label || ' (supporters-release)', m.kind, 'supporters-release', m.subject, m.body, true, m.sort_order, m.client_side, m.is_public
  FROM message_templates m
 WHERE m.tier = 'supporters' AND m.kind IN ('meta_context_card', 'meta_thank_you') AND m.is_active;

UPDATE message_templates SET body = replace(body, 'Lighthouse is 129 years old', 'Lighthouse is 133 years old')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-people';
UPDATE ad_drafts SET name = 'Supporters — A Club Is Its People (133 years)' WHERE key = 'supporters-people';

COMMIT;
