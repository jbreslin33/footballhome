-- 5173 — 📣 Men's by-season ad goes LIVE (owner 11/30: "a. yes. b. yes. i think we don't need zip if
-- we are using 7 mile radius").  The proposed draft (mig 5170) becomes the live men's year-round ad:
--   A. its caption replaces the live men's caption (tier mens-year-round, which
--      scripts/ads/swap-year-round-creative.js reads) and the by-season card is swapped onto the live ad;
--   B. the live ad set's geo went from 61 ZIPs (all Philly + inner South Jersey) to HOMES within 7 miles of
--      199 East Erie Avenue (Meta-side, done by hand alongside this migration).
-- No ZIP question on the lead form — the 7-mile radius already does that job. Same $10/day, men 18–65+.
-- Liga 2 is not on the new card (owner approved the card as drafted).
-- The draft row is archived: it lives on as the live Meta ad now.
BEGIN;

UPDATE message_templates live
   SET body = v2.body
  FROM message_templates v2
 WHERE live.kind = 'meta_ad_caption' AND live.tier = 'mens-year-round'
   AND v2.kind = 'meta_ad_caption' AND v2.tier = 'mens-year-round-v2';

UPDATE ad_drafts
   SET status = 'archived',
       audience = 'Men 18–65+ · homes within 7 miles of 199 East Erie Avenue (was 61 ZIPs) · no ZIP question — LIVE on the men''s year-round ad since 2026-11-30',
       updated_at = now()
 WHERE key = 'mens-year-round-v2';

INSERT INTO ad_state_changes (draft_id, to_state)
SELECT id, 'archived' FROM ad_drafts WHERE key = 'mens-year-round-v2';

COMMIT;
