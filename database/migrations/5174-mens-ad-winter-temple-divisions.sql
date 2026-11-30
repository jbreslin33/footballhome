-- 5174 — 📣 Men's ad: Winter = the three CASA Temple 7v7 divisions (owner 11/30: "for winter, CASA Temple
-- 7v7 Primera, CASA Temple 7v7 Segunda, CASA Temple 7v7 Tercera"). Caption for the live men's ad
-- (mens-year-round) and the archived by-season draft (mens-year-round-v2); the card is
-- scripts/generate-year-round-cards.js.
BEGIN;
UPDATE message_templates
   SET body = replace(body, '❄️ Winter — CASA Temple Indoor 7v7',
                      '❄️ Winter — CASA Temple 7v7 Primera · CASA Temple 7v7 Segunda · CASA Temple 7v7 Tercera')
 WHERE kind = 'meta_ad_caption' AND tier IN ('mens-year-round', 'mens-year-round-v2');
COMMIT;
