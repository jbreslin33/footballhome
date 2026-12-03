-- 🥁 Supporters: one more proposed ad, "A club is its people." (James 12/03: "supporters gropu ad. a club is the
-- people. lighthouse is 129 years old. we are lookikng for poeple who want to be part of someing special" ·
-- "eveyr club hits good and hard times. its the people that make the diff").  FH draft only (📝 Proposed, "Draft,
-- not in Meta yet"), same first-meeting form as the other shots (mig 5247).  Card: scripts/generate-imagine-ad.js
-- --only=supporters-people-ad.png (match-night scene; own top line, no "SINCE 1893" beside the 129 years).
BEGIN;

INSERT INTO ad_drafts (key, name, status, image_url, audience, daily_budget_usd, cta, project_code, created_at) VALUES
('supporters-people', 'Supporters — A Club Is Its People (129 years)', 'draft', '/images/posts/supporters-people-ad.png',
 'The 13 neighbourhood ZIPs · ages 21 and up · broad · the people angle', 3, 'SIGN_UP', 'supporters', now());

INSERT INTO message_templates (category, label, kind, tier, body, is_active, sort_order, client_side, is_public) VALUES
('Marketing', 'Meta ad caption — supporters, "A club is its people."', 'meta_ad_caption', 'supporters-people',
'A club is its people.

Lighthouse has played soccer in Philadelphia for 129 years. Every club has good times and hard times, and this one has had plenty of both. What kept it going was never an owner or a stadium. It was the people: the players, the families, the neighbours on the touchline, every generation.

Now Lighthouse is starting a supporters'' group, and we''re looking for people who want to be part of something special. There''s nothing to buy and nothing you need to know. What it becomes is up to the people who show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.', true, 8, true, false);

-- The draft shows the whole flow: the first-meeting form's card + thank-you (same form for every shot).
INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order, client_side, is_public)
SELECT m.category, m.label || ' (supporters-people)', m.kind, 'supporters-people', m.subject, m.body, true, m.sort_order, m.client_side, m.is_public
  FROM message_templates m
 WHERE m.tier = 'supporters' AND m.kind IN ('meta_context_card', 'meta_thank_you') AND m.is_active;

COMMIT;
