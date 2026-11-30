-- 📣 Get fans: the hybrid is chosen, rodeo first (James 11/30: "so default is rodeo if possible" · "then the
-- remainders we try to make big?" · "the hybrid could have targeted big days for just us with like a band?" ·
-- "we would not be able to really charge during rodeo as its their day pretty much" · "what benefit do we get with
-- or without rodeo?").
--   * Every home game that can go on a rodeo Saturday does (2 PM latest kickoff, cars on the side grass until ~4 PM).
--   * Every other home game is ours to make big; the biggest get a band, paid by advance tickets or a sponsor.
--   * Rodeo days: no charge of our own (Ramiro's day), so they are reach; our own days carry the money.
--   * New section "With or without the rodeo"; "Rodeo Saturday" rewritten from the 11 AM plan to 2 PM; the 11 AM
--     mentions elsewhere follow; Counting gains the rodeo → our own day measure; three new to-dos.
-- Section order after this: 1 Summary, 2 The plan, 3–5 Options, 6 With or without the rodeo, 7 All the ideas, …,
-- 21 Decisions.

BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 6;
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 106;

UPDATE proposal_sections s SET heading = 'Option 3: hybrid, rodeo first (chosen)', body = $b$**The default: rodeo if possible.** Every home game that can go on a rodeo Saturday goes there. **Every other home game is ours, and we try to make each one big.**
|Kind of day|What it's for|Money|How often
|**Rodeo day**|Reach: thousands walk past a live game on the way in|No charge of our own (it's Ramiro's day). His fee or share if he agrees; scarves and giving if he's fine with it|Every rodeo Saturday a league lets us use, 2 PM kickoff at the latest
|**Our day**|Supporters: everyone there chose to come|Members, per-game sponsors, food, giving, merch; a gate on non-BYOB days|Every other home game
|**Our big day, with a band**|The event we put on|**Advance tickets** or a presenting sponsor pay for the band; plus everything on our day|The best of our days, about one a month
**Rodeo days.** Kick off at 2 PM (the latest; noon also works). The cars use the side grass while we play and the pitch after our last game, about 4 PM. The entrance is next to the pitch, so the crowd walks past the game. Each rodeo crowd gets a free-ticket QR code for our next own home game.
**Our days, made big.** Every one gets the ticket-without-a-gate treatment (Option 1): free QR tickets as the forecast, the day sized to the count, a theme (1893 Heritage, a community's night, Youth Day, Fan Appreciation, a derby), the youth and women on the same day where we can.
**Our big days, with a band.** A ticketed event: set the number of advance tickets that pays for the band, stage and sound; reach it and the band is booked, miss it and a DJ plays. A local business can present the day and pay the band. BYOB or a gate, one per day, until the PLCB answers: a band on a gate day is the cleanest money day.
**Dates.** Off rodeo Saturdays and off the music festival hold (June 11–13, 2027). Sundays are APSL's normal window, no approvals needed.
**A season might run:** Sat April 10 rodeo opener (us at 2 PM) · our home games between, each made big · a Sunday in May, our first band day · Sat May 29 Memorial Day rodeo · a Sunday in June after the festival weekend, the second band day · the same rhythm to October.
**If the rodeo can't fit a game** (a league refuses, or Ramiro says no), that game simply becomes one of our days. Nothing is lost.
|Option|Crowd|Our control|Work|Risk
|**1 Ourselves**|Built from zero|All|All ours|Small crowds at first
|**2 Opening act**|Biggest, from day one|Ramiro's dates; kickoff by 2 PM|Mostly the rodeo's|APSL Saturday rules, his say
|**3 Hybrid, rodeo first**|Rodeo reach + our own supporters|Mostly ours|Most|Least: either half works alone$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 3: hybrid';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'**Money:** Ramiro''s fee or share if he agrees, vendor share, giving, scarves. No gate of our own: his ticket is the ticket.',
'**Money:** no charge of our own: it is Ramiro''s day and his gate. His fee or share if he agrees (the case: we bring his crowd in earlier and keep it longer), and scarves or giving only if he is fine with it. A rodeo day costs us the refs and the set-up; what we get is reach.'),
'APSL needs a Saturday-morning or midday exception from the conference',
'APSL needs a Saturday-midday exception from the conference')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 2: the opening act for the rodeo';

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 6, 'With or without the rodeo', $b$The rodeo gives us **reach**: thousands of people seeing a Lighthouse game. Our own days give us **supporters**: people who chose to come. The goal is supporters, so a rodeo day is worth it when some of its crowd come back to our own days.
**With the rodeo**
|Good|The catch
|A big crowd from the first game, walking past the pitch|They came for the rodeo; most watch a while and move on
|No promotion needed: his posts, announcer, tickets|His dates, his Saturdays; APSL needs an exception
|Food, drink and atmosphere already there|His vendors may clash with our BYOB and our food share
|Maybe a fee or a share from Ramiro|Unknown until we ask
|Big numbers for sponsors|A rodeo crowd is worth less to a sponsor than a soccer crowd
|A new audience|We don't know how many follow soccer (ask Ramiro)
|**Nothing to charge, nothing to sell tickets for**|**No money of our own that day: it's his day**
**Without the rodeo**
|Good|The catch
|Everyone came for us: the start of real supporters|Small at first; we build every crowd
|Our dates; Sunday is APSL's normal window|All the promotion is ours
|BYOB, the tailgate, the food share and the gate are ours|All the set-up and work are ours
|Clean numbers: we know what worked|
|Our name, our rituals, our members' day|
**What makes the rodeo pay off: catching its crowd.** A free-ticket QR code at the entrance next to the pitch, on Ramiro's flyers and from his announcer: "a free ticket for Lighthouse's next home game". Then count how many of those come to one of our own days (see Counting the crowd). If they come, the rodeo is feeding our supporters. If almost nobody does, cut back to one or two rodeo days a season.$b$
FROM proposals p WHERE p.code = 'get-fans';

UPDATE proposal_sections s SET body = $b$The game is the opening act: it kicks off by 2 PM, while the crowd comes in through the entrance next to the pitch.
|Time|What
|1:30|Teams on the field (the APSL asks for field access 30 minutes before kickoff)
|**2:00**|**Kickoff** (the latest on a rodeo day; noon also works)
|2:00 on|Rodeo gates open. The cars park on the side grass beside the main pitch while the game is played
|About 3:55|Final whistle. The pitch is cleared: goals, benches, corner flags off
|About 4:00|The cars take the pitch too
|2:00–midnight|Rodeo. Players, families and fans stay on
**What the APSL rules say** (Regulations & Club Manual 2026–27, section 3.2.3):
- Sunday kickoffs are 11 AM to 9 PM. Saturday kickoffs are **6 PM to 9 PM**.
- Any other day or time needs the **visiting team and the conference commissioner** to approve it before it goes on the schedule.
- The home team sets its venue and start times. Send them before the schedule is released (it is published at least 14 days before the season), or there is a fine.
- The 6 PM to 9 PM window does not work for us on a rodeo Saturday: by then the pitch is the car park, and without lights a 6 PM game only finishes in daylight from about mid-May to mid-August.
- **Each conference may set its own range**, before its season starts (section 3.2.3.1), and the 6 PM to 9 PM window applies only "as determined by the conference" otherwise. If the Delaware River Conference sets its Saturday range to include midday, our 2 PM game needs nobody's approval.
**Three routes, in order:**
|Route|Who decides|When
|1 The conference sets a Saturday range that includes midday|The Delaware River Conference|Before the 2027 season starts
|2 Each game approved as an exception|The visiting team and the commissioner|Before the schedule is released
|3 Plan B: the Sunday|Nobody: Sunday 11 AM to 9 PM is the normal window|Any time; after the schedule is out, at least 14 days ahead$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Rodeo Saturday: Lighthouse match day';

UPDATE proposal_sections s SET body = replace(replace(replace(s.body,
'If neither the conference nor the visitor will take a Saturday morning,', 'If neither the conference nor the visitor will take a Saturday midday game,'),
'give each rodeo weekend as "Saturday 11 AM, or Sunday if not"', 'give each rodeo weekend as "Saturday 2 PM, or Sunday if not"'),
'On a Sunday rodeo the same morning game works, inside the normal window.', 'On a Sunday rodeo the same 2 PM game works, inside the normal window.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Plan B: Sunday';

UPDATE proposal_sections s SET body = replace(replace(replace(s.body,
'"Lighthouse soccer free, 11 AM"', '"Lighthouse soccer free, 2 PM"'),
'"Lighthouse plays at 11 on the main field."', '"Lighthouse plays at 2 on the main field, right by the entrance."'),
'- **The early crowd.** Vendors, the rodeo''s staff and the first families arrive before the gates. A morning game is the thing to watch while they set up.',
'- **The arriving crowd.** The entrance is next to the pitch: everyone coming in at 2 PM walks past a live game. Hand them the free-ticket QR code for our next own home game.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Bringing the rodeo crowd over';

UPDATE proposal_sections s SET body = replace(replace(replace(s.body,
'Ask the Delaware River Conference to set its 2027 Saturday start-time range to include mornings.', 'Ask the Delaware River Conference to set its 2027 Saturday start-time range to include midday (2 PM).'),
'then each visitor must agree to a Saturday morning. Teams travelling far may not want an 11 AM start.', 'then each visitor must agree to a Saturday 2 PM game.'),
'- **Referees** for a Saturday morning.', '- **Referees** for a Saturday 2 PM game.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'What to check';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Compare** rodeo Saturdays with normal Sundays.',
'- **Compare** rodeo Saturdays with our own days, and our big band days with the rest.
- **Rodeo to our day:** free tickets claimed on a rodeo day, and how many of those people came to one of our own home games. That number decides how many rodeo days we keep.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Counting the crowd';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **Which option:** 1 ourselves, 2 the opening act for the rodeo, or 3 hybrid (leaning 3)?',
'- **Which option:** 3, hybrid with the rodeo first: decided 30 November.'),
'- **Kickoff:** 11 AM or noon on the Saturday, depending on when parking starts?',
'- **Kickoff on rodeo days:** 2 PM (the latest) or noon?
- **Band days:** which Sundays, and gate or BYOB on each?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE person_todos t SET body = 'Make the Get fans decisions: rodeo kickoff (2 PM or noon), band days and gate-or-BYOB, teams, BYOB, membership, supporters'' group lead'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Make the Get fans decisions%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body, (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York', v.due, p.todo_category_id, 1, '#projects/get-fans'
FROM proposals p,
(VALUES
 ('Ask the city whether our own band day needs an amplified-music or special-event permit', DATE '2027-01-04', DATE '2027-01-31'),
 ('Pick the band days (Sundays off rodeo Saturdays and the June 11–13 festival) once the schedules are out', DATE '2027-02-01', DATE '2027-02-15'),
 ('Band days: price a band, stage and sound; set the advance-ticket number; find a presenting sponsor', DATE '2027-02-01', DATE '2027-03-15')
) AS v(body, starts, due)
WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;

COMMIT;
