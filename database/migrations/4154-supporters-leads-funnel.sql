-- 🥁 #leads column for the supporters' ad: 'Lighthouse Keepers' (James 11/30 "should work just like youth,
-- men and women etc. goto leads page for supporters right?" · "ok founding keepers free, go ahead").
-- The ad's lead form lands in #leads like every other ad; the lead's link is the free LeagueApps page
-- (leagueapps_programs category 'supporters', is_membership false — added when the page exists, mig 4153).
--   fh_lead_audience: a Keepers / supporters label → 'supporters' (the LA category the close text links).
--   message_templates, tier = the funnel label 'Lighthouse Keepers' (fh_lead_first_text reads the exact
--   label; leads.js and fh_lead_copy try the label first): every player-facing lead message, rewritten
--   for a free supporters' sign-up — no fee, no practices, no rosters.
-- The lead_form_funnels row (form id → label) lands when the ad's lead form is built in Meta.
BEGIN;
CREATE OR REPLACE FUNCTION public.fh_lead_audience(p_label text)
 RETURNS text
 LANGUAGE sql
 IMMUTABLE
AS $function$
    SELECT CASE
        WHEN p_label ~* '(keeper|supporter)' THEN 'supporters'   -- 🥁 mig 4154
        WHEN p_label IN ('Youth (Grades 1–6)', 'Youth (Grades K–9)') THEN 'youth'
        WHEN p_label ILIKE '%women%' THEN 'women'
        WHEN p_label ILIKE '%girls%' THEN 'girls'
        WHEN p_label ILIKE '%boys%'  THEN 'boys'
        WHEN p_label ~* '(men|apsl|liga)' THEN 'men'
        WHEN p_label ~* 'youth' THEN 'youth'
    END
$function$;

DELETE FROM message_templates WHERE tier = 'Lighthouse Keepers' AND kind LIKE 'lead\_%';
INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, client_side) VALUES
('System', 'Lead — program (Lighthouse Keepers)', 'lead_program', 'Lighthouse Keepers', NULL,
 'Lighthouse Keepers supporters'' section', 0, true),
('System', 'Lead — club title (Lighthouse Keepers)', 'lead_club_title', 'Lighthouse Keepers', NULL,
 'The Lighthouse Keepers — Lighthouse 1893 supporters', 0, true),
('System', 'Lead — closer (Lighthouse Keepers)', 'lead_closer', 'Lighthouse Keepers', NULL,
 'glad you want to be a Founding Keeper', 0, true),
('System', 'Lead — first text (Lighthouse Keepers)', 'lead_first_sms', 'Lighthouse Keepers', NULL,
 'Hi {first}, {coachFirst} here from Lighthouse 1893. Thanks for signing up for the Lighthouse Keepers, our new supporters'' section! Want the link to register as a Founding Keeper? It''s free.', 0, true),
('System', 'Lead — first email (Lighthouse Keepers)', 'lead_first_email', 'Lighthouse Keepers', '{club_title}',
 'Hi {first},

{coachFirst} here from Lighthouse 1893. Thanks for signing up for the Lighthouse Keepers, our new supporters'' section.

Want the link to register as a Founding Keeper? It''s free.

Thanks,
{coachFirst}
Lighthouse 1893 SC
{outreach_email}', 0, true),
('System', 'Lead — more info text (Lighthouse Keepers)', 'lead_more_info_sms', 'Lighthouse Keepers', NULL,
 'Hi {first} — the Lighthouse Keepers are our new supporters'' section: the dugout end at every home game from spring 2027, a monthly supporters'' night at the club, run by the members. Founding Keepers join free: {links_inline}
Reply w/ any Qs — {coachFirst}', 0, true),
('System', 'Lead — more info email (Lighthouse Keepers)', 'lead_more_info_email', 'Lighthouse Keepers', NULL,
 'Hi {first},

Lighthouse has served Kensington and Fishtown since 1893. The Lighthouse Keepers are our new supporters'' section:

- The dugout end at every home game on our own ground, from our first home games in spring 2027.
- A monthly supporters'' night at the club: a game on TV, food and a short meeting, open to anyone.
- Run by the members: you elect your own officers and write your own rules, with the club''s backing.

Founding Keepers join free. Dues and the members'' scarf come later, once the members vote on them.

Register here: {link}

We''ll text you the date and place of the first meet-up before the season.

— {coachFirst}', 0, true),
('System', 'Lead — register (Lighthouse Keepers)', 'lead_register', 'Lighthouse Keepers', NULL,
 'Great. Founding Keepers join free on this link: {link}
We''ll text you when and where we first meet.', 0, true),
('System', 'Lead — close text (Lighthouse Keepers)', 'lead_close_sms', 'Lighthouse Keepers', NULL,
 'Great — {closer}. It''s free, register here: {links_inline}
We''ll text you the date and place of the first meet-up before the season.
— {coachFirst}', 0, true),
('System', 'Lead — close email (Lighthouse Keepers)', 'lead_close_email', 'Lighthouse Keepers', NULL,
 'Hi {first},

Great — {closer}. It''s free, register here:{links_block}

We''ll text you the date and place of the first meet-up before the season.

— {coachFirst}
Lighthouse 1893 SC', 0, true),
('System', 'Lead — welcome (Lighthouse Keepers)', 'lead_welcome', 'Lighthouse Keepers', 'Welcome to the Lighthouse Keepers',
 '🎉 You''re a Founding Keeper.

We''ll text you the date and place of the first meet-up before the season. Bring a friend.

See you at the dugout end. 🤝', 0, true);
COMMIT;
