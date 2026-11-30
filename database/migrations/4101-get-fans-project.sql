-- 📣 Get fans becomes a project: the plan, month by month, to the first home games in April 2027, and every
-- step a dated to-do under ✅ 📣 Get fans linked back to #proposals/rodeo-day-crowds (James 11/30: "this should be
-- more of a project then a proposal. we need like a plan and actionalble items" · "our next home games are not
-- till march at earliest but prob april" · "liga 1 home games and womens home games and youth home games all
-- start in april wiht liga 1 pssibibly in march" · "we try to avoid march due to grass field but can play thne" ·
-- "we own our own land we cand do byob" · "can we charge adminission?" · "yes we are a nonprofit").
--
-- BYOB law as checked 2026-11-30 (not legal advice; the December to-dos get the real answer):
--   18 Pa.C.S. §7328 (bottle club = alcohol not sold, operated for profit or pecuniary gain, admits patrons on a
--     fee, capacity 20+; a crime only where the municipality voted to prohibit them) — law.justia.com 2017 text.
--   Event guidance (Pittsburgh / PLCB, alcohol at events): alcohol cannot be predicated on an admission ticket,
--     donation or any fee.  PLCB advisory opinions bind the State Police BLCE for the facts presented.
--   Whether Philadelphia ever voted a bottle-club ban, or has its own BYOB ordinance: not found.
--
-- Section order after this: 1 Summary, 2 The plan, 3 Every home game, 4 BYOB, 5 Why fans, 6 Other clubs,
-- 7 Supporter culture, 8 Rodeo days, 9 Spring, 10 Rodeo Saturday, 11 Plan B, 12 Bringing the rodeo crowd,
-- 13 Other big days, 14 What to check, 15 Counting, 16 Decisions.  The old Steps section is replaced by the plan.

BEGIN;

UPDATE proposals SET
  title   = 'Get fans: filling Lighthouse home games',
  summary = 'From James Breslin: a project to build a supporter culture around Lighthouse so match days raise money for the club and the youth. Month-by-month plan to the first home games in April 2027 for every section, BYOB on our own land (free entry on BYOB days until the PLCB answers in writing), rodeo weekends as the first big days. Every step is a to-do under 📣 Get fans.',
  as_of   = DATE '2026-11-30'
WHERE code = 'rodeo-day-crowds';

-- Make room: 2..14 → 102..114, drop the old Steps (13 → 113), then close up to 5..16.
UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'rodeo-day-crowds' AND s.sort_order >= 2;
DELETE FROM proposal_sections s USING proposals p
  WHERE p.id = s.proposal_id AND p.code = 'rodeo-day-crowds' AND s.sort_order = 113;
UPDATE proposal_sections s SET sort_order = s.sort_order - 97
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'rodeo-day-crowds' AND s.sort_order BETWEEN 102 AND 112;
UPDATE proposal_sections s SET sort_order = 16
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'rodeo-day-crowds' AND s.sort_order = 114;

UPDATE proposal_sections s SET body = $b$From James Breslin.
Thousands of people come to Lighthouse for the rodeo and the concerts. Almost nobody comes to watch our soccer.
**The goal is fans: a supporter culture around Lighthouse**, people who come every home game, wear the scarf, sing, bring their kids, and back the club with their money. That money pays for the youth: coaches, kit, fields, fees.
**This is a project.** The plan below runs month by month to the first home games in **April 2027** (March only if a league insists; our grass needs the spring). Every step is a to-do in FH under **📣 Get fans**, with a due date and a link back here.
Three things we have that most clubs at our level don't:
- **Our own land.** Fans can bring their own beer and tailgate. Entry stays free on BYOB days until the state answers in writing (see BYOB on our own land).
- **The rodeo crowd**, already at the gate on spring and summer Saturdays.
- **Every section at home from April:** Liga 1, APSL, the women and the youth.
Clubs at our level have done it. Annapolis Blues drew 8,368 to their first home game in 2023 and 11,171 a year later. Detroit City started with five friends and a few thousand dollars and was later rebuilt by its supporters. None of them started with a crowd; they built one (see What other clubs did).$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'rodeo-day-crowds' AND s.sort_order = 1;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, v.sort_order, v.heading, v.body FROM proposals p,
(VALUES
 (2, 'The plan, month by month', $b$Each line is a to-do under 📣 Get fans. It shows in the to-do band from the start of its month.
|When|What|Due
|**December**|PLCB advisory opinion requested: BYOB with and without a gate (see BYOB on our own land)|Dec 15
|December|The city asked: any permit or zoning issue for BYOB home games|Dec 15
|December|Insurance agent: liquor liability for BYOB home games with youth on site|Dec 15
|December|League rules on alcohol at the venue: APSL, CASA, the women's and youth leagues|Dec 15
|December|Ramiro: 2027 rodeo dates, when parking starts, any Sundays, cross-promotion|Dec 19
|December|The decisions below made|Dec 31
|**January**|APSL: ask the conference for Saturday mornings; send home dates (rodeo weekends = Saturday 11 AM, or Sunday)|Jan 15
|January|Liga 1, women, youth: home-date requests, first home games in April for the grass|Jan 31
|January|The first five to ten supporters: a leader, a name, the march's meeting point|Jan 31
|January|The fans' vote: scarf design, group name, walk-out song|Jan 31
|**February**|Scarves ordered (6 to 8 weeks) for the first April home game|Feb 15
|February|The first local sponsors pitched, sold on the head count|Feb 28
|February|BYOB house rules written, from what the December answers say|Feb 28
|February|Membership and the giving QR code ready|Feb 28
|February|Match-day kit: bleachers facing the pitch, signs, announcer and music, a clicker|Feb 28
|**March**|Tell everyone: youth families, pickup lists, the rodeo's channels, Instagram, a flyer at every Lighthouse event|Mar 31
|March|Field ready: grass, lines, bleachers placed, where cars park|Mar 31
|March|Youth walk-out and Autograph Alley planned with the youth coaches|Mar 31
|**April**|The first home game is the dress rehearsal: head count, the gate question, a fix list|Apr 10
|April|Every home game counted; the first money report (what came in, what it paid for in the youth program)|Apr 30$b$),
 (3, 'Every home game, from April', $b$The plan is for every section, not just the men on rodeo weekends.
- **Why April.** Our grass is not ready in March. We ask each league for April home dates. If a March home game comes anyway, it is a quiet trial (count the crowd, test the set-up), not the launch.
- **The launch weekend.** The first big home weekend in April, with as many sections at home as we can line up, ideally on a rodeo Saturday. The rodeo season opens the second Saturday of April (April 10, 2027).
- **Every section's home game gets the same things:** the walk-out, the rituals, the head count, the giving QR code.
- **Each section brings its own crowd.** Youth games bring the parents. The men's games bring the supporters' group. The women's games get their own walk-out and their own players on the posts.
- **One list of every home game**, all sections, on the club's Instagram, the youth parents' chats, the pickup lists and the rodeo's channels.$b$),
 (4, 'BYOB on our own land', $b$We own our field, so fans can bring their own beer and tailgate. A rented city field can't offer that, and it turns a game into an afternoon out.
**The law, as checked on 30 November 2026 (not legal advice).** Who brings the beer is not the main question. Whether people pay to get in where drinking happens is.
- Pennsylvania's bottle-club law (18 Pa.C.S. §7328) describes a place where alcohol isn't sold, run for profit or gain, that **admits people for a fee** and holds 20 or more. It is a crime only where the town has voted to ban bottle clubs. We have not confirmed whether Philadelphia has.
- **We are a nonprofit**, and the money goes to the youth. That argues we are not run for profit or gain, and local bottle-club rules often exempt nonprofits. It is an argument, not a safe harbour.
- State guidance on events: alcohol must never be tied to a ticket, a donation or any other fee.
**Until we have it in writing:**
|Option|Risk
|**Free entry and BYOB.** Money from members, scarves, sponsors, the food share, giving|Lowest
|Free entry, paid extras (membership, scarf, reserved seats). Nothing paid is a ticket to drink|Low
|A gate on non-BYOB days; BYOB days free|Low
|**A gate and BYOB on the same day**|Only once the PLCB says yes in writing
**Getting the answer, in December:**
- A written **advisory opinion from the PLCB** on our exact facts: our own private land, a nonprofit youth club, fans bring their own, nothing alcoholic sold, a gate of $X, 100 to 500 people. An opinion binds the State Police liquor enforcement bureau for those facts.
- The **city**: any permit or zoning rule for BYOB home games, with and without a gate.
- Our **insurance agent**: liquor liability.
- Each **league's rules** on alcohol at the venue.
**House rules at every BYOB game (proposed):** the drinking area away from the youth and the walk-out; no glass; 21+ wristbands; one sober club person in charge; a set time when drinking ends.$b$)
) AS v(sort_order, heading, body)
WHERE p.code = 'rodeo-day-crowds';

UPDATE proposal_sections s SET body = $b$- **Go or no go:** do we ask Ramiro and the commissioner for rodeo-weekend home games in 2027?
- **Kickoff:** 11 AM or noon on the Saturday, depending on when parking starts?
- **The ask:** the conference's Saturday range first, then game-by-game approval, then Sunday?
- **Plan B:** Sunday after the rodeo when a Saturday is refused, yes?
- **Which teams:** every section at home from April (Liga 1, APSL, the women, the youth), yes?
- **BYOB:** yes at home games, with the house rules?
- **The gate:** free entry on BYOB days; a gate on other days; a gate on BYOB days only if the PLCB says yes in writing?
- **Lights:** price rented light towers for normal-day evening games, or stay daylight only?
- **Supporters' group:** who leads it, and where the march starts?
- **Membership:** do we sell a yearly club membership in 2027, and what comes with it?
- **The fans' vote:** what do they choose first: the scarf, the group's name, the walk-out song?$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'rodeo-day-crowds' AND s.sort_order = 16;

-- The to-dos: James's (person 1), one box in the band, each shown from the start of its month (9 AM club time).
INSERT INTO todo_categories (name, icon, sort_order) VALUES ('Get fans', '📣', 11);

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body,
       CASE WHEN v.starts IS NULL THEN NULL ELSE (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York' END,
       v.due, c.id, 1, '#proposals/rodeo-day-crowds'
FROM (SELECT id FROM todo_categories WHERE name = 'Get fans' ORDER BY id DESC LIMIT 1) c,
(VALUES
 ('Send the PLCB an advisory-opinion request: BYOB at home games with and without a gate (own land, nonprofit, fans bring their own, nothing sold, 100–500 people)', NULL::date, DATE '2026-12-15'),
 ('Ask the city (L&I / zoning) whether BYOB home games need any permit, with and without a gate', NULL, DATE '2026-12-15'),
 ('Call the insurance agent: liquor liability for BYOB home games with youth on site', NULL, DATE '2026-12-15'),
 ('Check alcohol-at-the-venue rules: APSL, CASA, the women''s and youth leagues', NULL, DATE '2026-12-15'),
 ('Ramiro: 2027 rodeo dates, when parking starts on each, any Sundays, cross-promotion', NULL, DATE '2026-12-19'),
 ('Make the Get fans decisions (teams, BYOB, the gate, membership, supporters'' group lead)', NULL, DATE '2026-12-31'),
 ('APSL: ask the conference for Saturday-morning kickoffs; send home dates (rodeo weekends = Sat 11 AM, or Sunday)', DATE '2027-01-04', DATE '2027-01-15'),
 ('Liga 1, women, youth: send home-date requests; ask for first home games in April (grass)', DATE '2027-01-04', DATE '2027-01-31'),
 ('Find the first five to ten supporters: a leader, a name, the march''s meeting point', DATE '2027-01-04', DATE '2027-01-31'),
 ('Run the fans'' vote: scarf design, group name, walk-out song', DATE '2027-01-04', DATE '2027-01-31'),
 ('Order the scarves (6–8 weeks) for the first April home game', DATE '2027-02-01', DATE '2027-02-15'),
 ('Pitch the first local sponsors, sold on the head count', DATE '2027-02-01', DATE '2027-02-28'),
 ('Write the BYOB house rules from the December answers', DATE '2027-02-01', DATE '2027-02-28'),
 ('Membership and the giving QR code ready', DATE '2027-02-01', DATE '2027-02-28'),
 ('Match-day kit: bleachers facing the pitch, signs, announcer and music, a clicker', DATE '2027-02-01', DATE '2027-02-28'),
 ('Tell everyone the home games: youth families, pickup lists, rodeo channels, Instagram, a flyer at every Lighthouse event', DATE '2027-03-01', DATE '2027-03-31'),
 ('Field ready for April: grass, lines, bleachers placed, where cars park', DATE '2027-03-01', DATE '2027-03-31'),
 ('Plan the youth walk-out and Autograph Alley with the youth coaches', DATE '2027-03-01', DATE '2027-03-31'),
 ('First home game = dress rehearsal: head count, the gate question, a fix list', DATE '2027-04-01', DATE '2027-04-10'),
 ('Count every home game; first money report (what came in, what it paid for in the youth program)', DATE '2027-04-01', DATE '2027-04-30')
) AS v(body, starts, due);

COMMIT;
