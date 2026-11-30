-- 📣 Get fans: three ways to run it, side by side (James 11/30: "ok we need 3 sections. 1 we do it ourselves wo
-- rodeo. 2 we work with rodeo and basically become an opening act for rodeo. 3 hybrid").  Option 1 carries the
-- "ticket without a gate" model from the same conversation ("what is a ticket … the money for the event is spent
-- based on projected sales right?"): free QR tickets = the forecast, memberships and sponsors sold ahead = the
-- money up front, the event layer sized to the count.  Option 2 names the catch found in the rodeo facts: the
-- rodeo crowd arrives at 2 PM, but the field is its car park, so an opening act needs Ramiro to open earlier or
-- park elsewhere (James, same day: "the rodeo entrance is next to field. rodeo uses field to park on lol").
-- No money figure here is invented; Ramiro's side is all questions.
--
-- Section order after this: 1 Summary, 2 The plan, 3 Option 1, 4 Option 2, 5 Option 3, 6 All the ideas, 7 Every
-- home game, 8 BYOB, 9 Why fans, 10 Other clubs, 11 Supporter culture, 12 Rodeo days, 13 Spring, 14 Rodeo
-- Saturday, 15 Plan B, 16 Bringing the rodeo crowd, 17 Other big days, 18 What to check, 19 Counting, 20 Decisions.

BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 3;
UPDATE proposal_sections s SET sort_order = s.sort_order - 97
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 103;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, v.sort_order, v.heading, v.body FROM proposals p,
(VALUES
 (3, 'Option 1: we do it ourselves', $b$Our own match days, on our own dates, without the rodeo. We pick the day, the kickoff and the size.
**How it works: a ticket without a gate.** A ticket does three jobs: it tells you how many are coming, it brings the money in before the day, and people who claimed one turn up. We get all three without charging at the gate:
|Ticket job|How we get it
|**How many are coming**|A **free QR ticket** for every home game (🎟 Tickets). The count a week out sizes the day
|**Money before the day**|**Memberships sold January to March** (the season ticket) and **sponsors signed per game** ("presented by …"), scarves pre-ordered
|**People turn up**|A claimed ticket with a name, a text the day before, a scarf on the fifth visit
**The day grows with the count** (thresholds set once each extra is priced):
|Claimed a week out|That game gets
|Under 100|Announcer, music, the walk-out, the giving QR code
|100 to 300|Plus the kids' zone, a food truck, the half-time challenge
|300 and up, or a festival day|Plus a DJ, tents, extra toilets, a sponsor's giveaway
**Days:** Sundays 11 AM to sunset for APSL (its normal window, nobody's approval needed); Liga 1, the women and the youth on their leagues' days. Festival days put youth, women and men on one day.
**BYOB:** yes, on our own land. Entry stays free for everyone; membership buys perks (a scarf, a members' section, a vote), never entry, until the PLCB answers in writing.
**Money:** members, per-game sponsors, food share, giving, scarves, a raffle once licensed. The aim: every home game covers at least its own refs (APSL $310).
**Good:** our dates, our times, our crowd and our brand; every home game counts; no field-parking clash.
**Hard:** we build every crowd from nothing; all the work and the set-up are ours.$b$),
 (4, 'Option 2: the opening act for the rodeo', $b$We play on rodeo days, as the first thing on Ramiro's bill. His crowd is already coming; our game is part of their day.
**The site works for us:** the rodeo entrance is right next to our field, so every rodeo-goer walks past the pitch on the way in.
**The catch: timing and parking.** The rodeo gates open at 2 PM, and the rodeo parks its crowd on our field. A game that ends before the cars come (an 11 AM kickoff) finishes before most of the crowd arrives. To be a real opening act, one of these has to change:
- **Ramiro opens earlier** (noon), with the soccer as the draw, and the crowd watches the second half.
- **Parking moves** off our pitch to another part of the site, so we can play 12 to 2 or 1 to 3 with the crowd arriving.
- **We play a shorter show game** right before the gates, if the leagues won't fit: a youth game, a pickup final, a women's friendly.
**What we ask Ramiro for:**
- The 2027 dates and the time parking starts on each.
- Earlier gates, or parking off the pitch, on our game days.
- The game on his posts, flyers, tickets ("Lighthouse soccer free, 12 PM") and his announcer.
- **A fee or a share**: we bring his crowd in earlier and keep them longer, which sells his food and drink. Ask what he would pay or share. Nothing assumed.
- Who sells drinks on his days, and how our BYOB fits (or doesn't) with his vendors and his permits.
**Days:** only rodeo Saturdays, April to October (11 to 17 a season). APSL needs a Saturday-morning or midday exception from the conference (see Rodeo Saturday and Plan B).
**Money:** Ramiro's fee or share if he agrees, vendor share, giving, scarves. No gate of our own: his ticket is the ticket.
**Good:** the biggest crowd we can reach, no promotion of our own needed, the rodeo does the heavy lifting.
**Hard:** his dates, not ours; the parking clash; APSL Saturday rules; the crowd came for the rodeo, so fans have to be won over one game at a time.$b$),
 (5, 'Option 3: hybrid', $b$Our own match days most weeks (Option 1), and the rodeo as the big days (Option 2).
- **Most home games:** ours, Sundays and league days, free QR tickets, memberships and sponsors, BYOB.
- **Four to six big days a season** on rodeo weekends: the season opener (rodeo opener Saturday April 10, 2027), Memorial Day weekend (Saturday May 29, 2027), a summer date, Columbus Day weekend. On those, we are the opening act if Ramiro opens earlier or moves parking; otherwise we play the Sunday and sell it at Saturday's rodeo.
- **The rodeo feeds our own days:** every rodeo crowd gets our next home game on a flyer, a QR code for a free ticket, and the announcer.
- **Members and sponsors** are sold the whole season: our days and the rodeo days.
**Good:** a crowd every week that is ours, plus the rodeo's reach on the days it fits; if the rodeo talks go nowhere, Option 1 still stands.
**Hard:** two kinds of match day to run.
|Option|Crowd|Our control|Work|Risk
|**1 Ourselves**|Built from zero|All|All ours|Small crowds at first
|**2 Opening act**|Biggest, from day one|Ramiro's dates and times|Mostly the rodeo's|Parking, APSL rules, his say
|**3 Hybrid**|Ours weekly + rodeo peaks|Mostly ours|Most|Least: either half works alone
**Leaning:** Option 3. Build our own crowd every week, and use the rodeo for the big days where Ramiro can make the timing work.$b$)
) AS v(sort_order, heading, body)
WHERE p.code = 'get-fans';

UPDATE proposal_sections s SET body = replace(s.body,
  '- **Go or no go:** do we ask Ramiro and the commissioner for rodeo-weekend home games in 2027?',
  '- **Which option:** 1 ourselves, 2 the opening act for the rodeo, or 3 hybrid (leaning 3)?
- **Go or no go:** do we ask Ramiro and the commissioner for rodeo-weekend home games in 2027?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE person_todos t SET body = 'Ramiro: 2027 rodeo dates, when parking starts on each, any Sundays; for the opening act: earlier gates or parking off the pitch, our game on his posts and announcer, a fee or share, who sells drinks and how our BYOB fits'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id
   AND t.body = 'Ramiro: 2027 rodeo dates, when parking starts on each, any Sundays, cross-promotion';
UPDATE person_todos t SET body = 'Make the Get fans decisions: which option (1 ourselves / 2 opening act / 3 hybrid), teams, BYOB, the gate, membership, supporters'' group lead'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id
   AND t.body = 'Make the Get fans decisions (teams, BYOB, the gate, membership, supporters'' group lead)';

-- Option 1's money arrives before April only if memberships open in January, and the size tiers need prices.
INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body, (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York', v.due, p.todo_category_id, 1, '#projects/get-fans'
FROM proposals p,
(VALUES
 ('Open 2027 memberships (perks, not entry) so the money is in before April', DATE '2027-01-04', DATE '2027-01-31'),
 ('Price each match-day extra (toilets, tents, DJ, kids'' zone, food truck) and set the size tiers by claimed tickets', DATE '2027-02-01', DATE '2027-02-15')
) AS v(body, starts, due)
WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;

COMMIT;
