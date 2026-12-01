-- 🥁 Supporters' words, for who they're really for and without promising what the group is (James 11/30:
-- "our audience is hipsters that live in center city, northern liberties, fishtown, east and west kensington, etc" ·
-- "a neigbhoorhood dump is warranted" · "add brewerytown and olde kensington, go" · "also don't be presumptions in
-- what it entails. maybe say a supporters group to decide. like leave it open but intriguing").
--   Ad caption: the neighbourhood roll call, the club (Erie Ave, 1893, oldest still going, older than the Eagles),
--     and the group left open — what it becomes is up to the people who start it.  No scarves / songs / nights.
--   Lead "more info" text + email, and the LeagueApps description on #projects/supporters: the same — the
--     specifics (dugout end, monthly night, officers, scarf) out, "the founding members decide" in.
BEGIN;
UPDATE message_templates SET body =
'Fishtown. Northern Liberties. Olde Kensington. East and West Kensington. Port Richmond. Brewerytown. Fairmount. Center City. Old City. Queen Village.

There''s a soccer club on Erie Ave that''s been playing since 1893, America''s oldest still going. No stadium, no billionaire owner: a club older than the Eagles.

Now it''s getting a supporters'' group, the Lighthouse Keepers. What it turns into is up to the people who start it.

Founding members join free. Sign up and we''ll text you when we first meet.',
       updated_at = now()
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters';

UPDATE message_templates SET body =
'Hi {first} — Lighthouse 1893 has played on Erie Ave since 1893, and now it''s getting a supporters'' group, the Lighthouse Keepers. What it turns into is up to the people who start it. Founding members join free: {links_inline}
Reply w/ any Qs — {coachFirst}', updated_at = now()
 WHERE kind = 'lead_more_info_sms' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body =
'Hi {first},

Lighthouse has played on Erie Ave since 1893, America''s oldest soccer club still going. Now it''s getting a supporters'' group: the Lighthouse Keepers.

What it turns into is up to the people who start it. The founding members decide what the Keepers are, how they''re run and what they do.

Founding members join free. Register here: {link}

We''ll text you the date and place of the first meet-up.

— {coachFirst}', updated_at = now()
 WHERE kind = 'lead_more_info_email' AND tier = 'Lighthouse Keepers';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'**What it is**
- The dugout end at every home game on our own ground, from our first home games in spring 2027 (men, women and youth).
- A monthly supporters'' night at the club: a game on TV, food and a short meeting, open to anyone.
- Run by the members: you elect your own officers and write your own rules, with the club''s backing.',
'**What it is**
That''s up to the people who start it. The founding members decide what the Keepers are, how they''re run and what they do, with the club behind them.'),
'Nothing to pay now. Dues and the members'' scarf come later, once the members vote on them. Founding Members are the people who start it.',
'Nothing to pay. Founding Members are the people who start it.')
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.heading = 'LeagueApps page: copy this';
COMMIT;
