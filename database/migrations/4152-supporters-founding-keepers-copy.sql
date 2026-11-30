-- 🥁 Supporters' ad words: Founding Keepers join free (James 11/30: "i think dues can come later right?" ·
-- "unless we think that will make people think its not serious?" → "ok founding keepers free, go ahead").
-- The ad works like the youth / men's / women's ads: Meta lead form → #leads → the lead gets the LeagueApps
-- page (a free "Lighthouse Keepers — Founding Member" program, dup of the free pickup one).  Free, but
-- serious: "Founding" is a status only available now, dues and the members' scarf come once the members
-- vote on them (the officers' election is already in the plan).  "There's nothing to sell" dropped — dues
-- are coming.  Words read by scripts/ads/create-ad.js and the #ad-preview draft (tier = draft key).
BEGIN;
UPDATE message_templates SET body =
'Lighthouse has served Kensington and Fishtown since 1893.

This spring we''re forming the Lighthouse Keepers, our supporters'' section: the dugout end, every home game, on our own ground.

Founding Keepers join free. Dues and the members'' scarf come later, once the members vote on them.

It''s for people who want to stand behind this club and this neighbourhood. Sign up and we''ll tell you when we first meet.',
       updated_at = now()
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters';

UPDATE message_templates SET subject = 'Become a Founding Keeper',
       body = 'Free for founding members.
Your name, email and number. We''ll text you when and where we first meet, before the season.',
       updated_at = now()
 WHERE kind = 'meta_context_card' AND tier = 'supporters';

UPDATE message_templates SET subject = 'You''re a Founding Keeper.',
       body = 'We''ll be in touch before the first meet-up. See you at the dugout end.',
       updated_at = now()
 WHERE kind = 'meta_thank_you' AND tier = 'supporters';

UPDATE ad_drafts SET name = 'Lighthouse Keepers — Founding Members (free)', updated_at = now()
 WHERE key = 'supporters';
COMMIT;
