-- 🥁 Supporters: no group name in public yet, and the ads become a call to come to the first meeting
-- (James 12/01: "i think we don't use a name for group yet right?" · "this is a call to action. to start meeting" ·
-- "we have to start meeting like saturday nights 1x month or somthng" · 2nd Saturday · "we would meet at the barn
-- thats fine left unsaid would be it moved to cabin or dugint" · "dugout or club house").
--   Decided: the supporters' night = the 2nd Saturday of every month, 7 PM, at the Barn (Lighthouse Field, Front &
--   Erie); first one Saturday 9 January 2027.  Unsaid in public: it can move to the dugout or the clubhouse.
--   Every public line drops "Lighthouse Keepers" / "Founding Keeper": both ad captions, the lead form card + thank-you
--   (a new Meta form — forms can't be edited — mapped to the same #leads column), and every lead text/email.
--   "Keepers" stays the working name inside FH (tier key, #leads column, project notes) for the members to take or not.
-- NB the copy names 9 January: after that night it needs the next date (or a "2nd Saturday" only line).
BEGIN;

-- ── The ads ──────────────────────────────────────────────────────────────────────────────────────────────────────
UPDATE message_templates SET body =
'Fishtown. Northern Liberties. Olde Kensington. East and West Kensington. Port Richmond. Brewerytown. Fairmount. Center City. Old City. Queen Village.

There''s a soccer club on Erie Ave that''s been playing since 1893, America''s oldest still going. No stadium, no billionaire owner: a club older than the Eagles.

Now it''s starting a supporters'' group, and what it turns into is up to the people who show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.',
       updated_at = now()
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters';

UPDATE message_templates SET body =
'Imagine it.

Lighthouse against a pro team in the US Open Cup. Front & Erie, in the heart of Philadelphia. The end behind the goal packed and loud, and you''re one of the reasons it''s there.

It''s happened on this ground before. Manchester United played here in 1952. The Uhrik Truckers, champions of the American Soccer League, made it their home. Lighthouse won five national junior titles, and its players went on to the Olympics and the World Cup. Seven of them are in the National Soccer Hall of Fame, and a Lighthouse man helped found it.

Lighthouse has played since 1893. Now it''s starting a supporters'' group, and what it turns into is up to the people who show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.',
       updated_at = now()
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-imagine';

-- The lead form (Meta: card bullets ≤ 80 chars, titles ≤ 60).
UPDATE message_templates SET subject = 'Come to the first meeting', body =
'Saturday, January 9, 7 PM, the Barn at Lighthouse Field.
Then the second Saturday of every month. Free.
Your name, email and number, and we''ll text you a reminder.', updated_at = now()
 WHERE kind = 'meta_context_card' AND tier = 'supporters';

UPDATE message_templates SET subject = 'See you January 9.', body =
'7 PM at the Barn, Lighthouse Field, Front & Erie. Bring a friend. We''ll text you a reminder the week before.', updated_at = now()
 WHERE kind = 'meta_thank_you' AND tier = 'supporters';

-- ── The #leads messages (tier key 'Lighthouse Keepers' stays: it is the column's internal name) ─────────────────
UPDATE message_templates SET body = 'Lighthouse supporters'' group', updated_at = now()
 WHERE kind = 'lead_program' AND tier = 'Lighthouse Keepers';
UPDATE message_templates SET body = 'Lighthouse 1893 supporters'' group', updated_at = now()
 WHERE kind = 'lead_club_title' AND tier = 'Lighthouse Keepers';
UPDATE message_templates SET body = 'glad you''re coming to the first meeting', updated_at = now()
 WHERE kind = 'lead_closer' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body =
'Hi {first}, {coachFirst} here from Lighthouse 1893. Thanks for signing up for our new supporters'' group! First meeting is Saturday, Jan 9, 7 PM at the Barn, Lighthouse Field (Front & Erie). Want the link to register? It''s free.', updated_at = now()
 WHERE kind = 'lead_first_sms' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body =
'Hi {first},

{coachFirst} here from Lighthouse 1893. Thanks for signing up for our new supporters'' group.

The first meeting is Saturday, January 9, 7 PM, at the Barn, Lighthouse Field (Front & Erie). Then the second Saturday of every month.

Want the link to register? It''s free.

Thanks,
{coachFirst}
Lighthouse 1893 SC
{outreach_email}', updated_at = now()
 WHERE kind = 'lead_first_email' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body =
'Hi {first} — Lighthouse 1893 has played on Erie Ave since 1893, and now it''s starting a supporters'' group. What it turns into is up to the people who show up. First meeting Sat Jan 9, 7 PM, the Barn at Lighthouse Field, then the 2nd Saturday monthly. Free: {links_inline}
Reply w/ any Qs — {coachFirst}', updated_at = now()
 WHERE kind = 'lead_more_info_sms' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body =
'Hi {first},

Lighthouse has played on Erie Ave since 1893, America''s oldest soccer club still going. Now it''s starting a supporters'' group.

What it turns into is up to the people who show up. The first members decide what the group is, what it''s called, how it''s run and what it does.

The first meeting is Saturday, January 9, 7 PM, at the Barn, Lighthouse Field (Front & Erie). Then the second Saturday of every month.

It''s free. Register here: {link}

— {coachFirst}', updated_at = now()
 WHERE kind = 'lead_more_info_email' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body =
'Great. It''s free on this link: {link}
First meeting Saturday, Jan 9, 7 PM, the Barn at Lighthouse Field. We''ll text you a reminder.', updated_at = now()
 WHERE kind = 'lead_register' AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET body = replace(body,
'We''ll text you the date and place of the first meet-up before the season.',
'First meeting: Saturday, Jan 9, 7 PM, the Barn at Lighthouse Field. We''ll text you a reminder.'), updated_at = now()
 WHERE kind IN ('lead_close_sms', 'lead_close_email') AND tier = 'Lighthouse Keepers';

UPDATE message_templates SET subject = 'Welcome to the Lighthouse supporters'' group', body =
'🎉 You''re in.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field (Front & Erie). Then the second Saturday of every month. Bring a friend.

See you there. 🤝', updated_at = now()
 WHERE kind = 'lead_welcome' AND tier = 'Lighthouse Keepers';

-- ── The project (#projects/supporters) ───────────────────────────────────────────────────────────────────────────
UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **The name:** "the Lighthouse Keepers" (James''s working name); the first members confirm it at the first supporters'' night.',
'- **The name:** no name in public yet (decided 1 December): the ads ask people to come to the first meeting, and the members name the group. "The Lighthouse Keepers" stays James''s working name for them to take or leave.'),
'- **The supporters'' night:** which night of the month, and where first (the Barn if free, the Cabin, the dugout)?',
'- **The supporters'' night:** decided 1 December: the **second Saturday of every month, 7 PM, at the Barn**; first one **Saturday 9 January 2027**. Not said in public: it can move to the dugout or the clubhouse.')
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.heading = 'Decisions';

UPDATE proposal_sections s SET body = replace(s.body,
'**The name: the Lighthouse Keepers** (working name, for the first members to confirm).',
'**The name: the Lighthouse Keepers** (working name only, not used in public: the members name the group).')
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.heading = 'Summary';

UPDATE proposal_sections s SET body = replace(s.body, s.body,
'**Set up in LeagueApps:** the programme exists (5246540, Lighthouse Supporters Group Membership, $0). Change its description to this:

**Description (paste from here down):**

**Lighthouse supporters'' group (free)**

Lighthouse has served Kensington and Fishtown since 1893. Now it''s starting a supporters'' group, for people who want to stand behind this club and this neighbourhood.

**What it is**
That''s up to the people who show up. The first members decide what the group is, what it''s called, how it''s run and what it does, with the club behind them.

**When and where**
The first meeting is **Saturday, January 9, 7 PM, at the Barn, Lighthouse Field (Front & Erie)**. Then the second Saturday of every month.

**It''s free.** Register here and we''ll text you a reminder before the first meeting.

Questions? Text the club at (215) 769-9197.')
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.heading = 'LeagueApps page: copy this';

-- The meet-up to-do gets its date; the Barn needs booking for the night.
UPDATE person_todos SET due_on = DATE '2027-01-09', title = 'First supporters'' meeting, Sat Jan 9',
       body = 'First supporters'' meeting: Saturday 9 January 2027, 7 PM, the Barn (book it with Julian for every 2nd Saturday; fallback the dugout or the clubhouse). Then the 2nd Saturday of every month. Start their group chat that night; the members begin choosing the name.'
 WHERE id = 132;

COMMIT;
