-- 5170 — 📝 Proposed men's ad: what we play, season by season (owner 11/30: "we want the
-- "seasons" laid out. of what we play on graphic and text" · "is this in proposed?").
-- A draft on 📣 Ads → 📝 Proposed (ad_drafts, mig 4150); nothing changes in Meta. Card =
-- scripts/generate-year-round-cards.js mens-year-round-ad (bySeason), copied to
-- images/posts/mens-year-round-ad-proposed.png. Planned with it: 7-mile radius around the
-- complex in place of the 61 ZIPs, and a ZIP question on the lead form.
BEGIN;

INSERT INTO ad_drafts (key, name, status, image_url, audience, daily_budget_usd, cta)
SELECT 'mens-year-round-v2', 'Lighthouse Mens Club — Soccer All Year Round (by season)', 'draft',
       '/images/posts/mens-year-round-ad-proposed.png',
       'Men 18–65+ · 7-mile radius around 199 East Erie Avenue (now: 61 ZIPs, all of Philly + inner South Jersey) · lead form adds a ZIP question',
       10.00, 'SIGN_UP'
 WHERE NOT EXISTS (SELECT 1 FROM ad_drafts WHERE key = 'mens-year-round-v2');

INSERT INTO message_templates (category, label, kind, tier, subject, body, client_side, sort_order)
SELECT 'Meta ads', 'Men''s year-round ad caption (by season)', 'meta_ad_caption', 'mens-year-round-v2', NULL,
'⚽ LIGHTHOUSE MENS CLUB — SOCCER ALL YEAR ROUND

💵 $35/month membership — uniform included

What we play, all year:
🍂 Fall — APSL · CASA Liga 1 · US Open Cup · US Amateur Cup
❄️ Winter — CASA Temple Indoor 7v7
🌸 Spring — APSL · CASA Liga 1 · State Cup · CASA Friendlies
☀️ Summer — CASA Grass Roots Cup · U23 · CASA Super Cup · APSL Friendlies

Training Tue–Fri 7–8:30pm + Sat 11am–12:30pm — make any two.
Join anytime — all skill levels welcome.
🇺🇸 US Soccer affiliated. America''s oldest active ⚽ club.

📍 Lighthouse Sports Complex
199 East Erie Avenue, Philadelphia, PA 19140

📧 Questions? soccer@lighthouse1893.org

#Lighthouse1893 #APSL #Liga1 #PhillySoccer #MensSoccer', false, 0
 WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'meta_ad_caption' AND tier = 'mens-year-round-v2');

-- Context card + thank-you screen: same as the live men's ad.
INSERT INTO message_templates (category, label, kind, tier, subject, body, client_side, sort_order)
SELECT m.category, m.label || ' (by season)', m.kind, 'mens-year-round-v2', m.subject, m.body, m.client_side, m.sort_order
  FROM message_templates m
 WHERE m.kind IN ('meta_context_card', 'meta_thank_you') AND m.tier = 'mens-year-round'
   AND NOT EXISTS (SELECT 1 FROM message_templates x WHERE x.kind = m.kind AND x.tier = 'mens-year-round-v2');

COMMIT;
