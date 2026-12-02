-- 🥁 Supporters' ads: 21 and up, no top age (James 12/01 "age 20 and up right? its supporters" · "21 and up").
-- Meta's top is 65 = 65+.  Both Meta ad sets switched by hand (Graph API, still PAUSED); create-ad.js 'supporters'
-- spec → 21–65 (supporters-imagine shares it); the four drafts' audience lines say 21+.
BEGIN;
UPDATE ad_drafts SET audience = regexp_replace(audience, 'ages \d+–\d+', 'ages 21 and up'), updated_at = now()
 WHERE key IN ('supporters-here-before', 'supporters-your-end', 'supporters-saturday', 'supporters-your-turn');
COMMIT;
