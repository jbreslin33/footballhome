-- 📣 Get fans: the Barn on big-game days (James 11/30: "we could have games on in barn then the supporters leave
-- the barn to walk a little bit to the game? or they stay and some tvs have pro soccer and some have our game
-- streamed?" · "yes add it. and for barn if its rented we can't use it unless we reserved it but the issue is that
-- takes money away from the club").  Pre-game watch party → the march out to the stand → back after the game;
-- our own game on the Barn TVs only for rain, overflow, half-time and after.  Barn rentals are club income, so a
-- rental always wins: the Barn is ours on a big-game day only when nobody has booked it, with a fallback outside.

BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 10;
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 110;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 10, 'The Barn on big-game days', $b$**The Barn is where the day starts and ends; the pitch is where the game is watched.**
- **Before:** supporters gather in the Barn with pro soccer on the TVs: the reason to come early. Premier League games are mostly weekend mornings and middays Eastern time, so a Sunday early-afternoon big game follows straight on.
- **The march:** about 15 minutes before kickoff the supporters leave the Barn together, with the drum and flags, and walk out to their section of the stand. Short, on our own land, every big game.
- **After:** back to the Barn. The players come in, Autograph Alley, highlights and the late pro games on the TVs.
- **Our own game on the Barn TVs** only when it rains or the stand is full, and at half-time and after the game for replays. Otherwise every TV watcher is one less person at the pitch: out of the head count, the noise and what sponsors see.
- **Drinks in the Barn:** the same as the BYOB zone. Our land, we sell and hand out nothing, 21 and over.
**A rental always wins.** Barn rentals are club money, so we don't block the Barn for a big game.
- The Barn is ours on a big-game day **only if nobody has booked it**. Most rentals are Saturdays; most big games are Sundays, so the clash should be rare.
- **Check the bookings** for every big-game date once the schedules are out, and again a week before.
- **If it's rented:** the pre-game moves outside: a tent by the BYOB zone with one TV, and the march starts from there.
- **If a Saturday big game ever lands on a rental,** keep the game's noise and parking clear of the party.
**To check:** showing pro soccer to a crowd usually needs a commercial TV account rather than a home one. Check what the Barn's subscriptions allow before the first big game.$b$
FROM proposals p WHERE p.code = 'get-fans';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **The march.** Before every home game the supporters walk in together from one meeting point (the Barn, or a bar or restaurant nearby), with the drum, through the gate to their stand.',
'- **The march.** Before every big game the supporters leave the Barn together, after the pre-game watch party, and walk out to their stand with the drum and flags (see The Barn on big-game days). Copied from Detroit City''s Northern Guard, who march from a bar through the streets.'),
'- **The Barn.** Watch parties for big games with the players there, like Detroit City''s fieldhouse.',
'- **The Barn.** Pre-game watch party and the after-game gathering with the players, like Detroit City''s fieldhouse, when no rental has it.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'A supporter culture at Lighthouse';

UPDATE proposal_sections s SET body = replace(s.body,
'- **The rest of the event:** the BYOB zone, the supporters'' march, the walk-out with the youth, kids'' zone, food trucks, Autograph Alley.',
'- **The rest of the event:** the Barn pre-game and the march out of it, the BYOB zone, the walk-out with the youth, kids'' zone, food trucks, Autograph Alley.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body, (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York', v.due, p.todo_category_id, 1, '#projects/get-fans'
FROM proposals p,
(VALUES
 ('Barn: check rentals on every big-game date (a rental always wins); if free, it hosts the pre-game; if not, a tent by the BYOB zone', DATE '2027-02-01', DATE '2027-02-28'),
 ('Barn TVs: does our subscription allow showing pro soccer to a crowd, or do we need a commercial account?', DATE '2027-02-01', DATE '2027-03-15')
) AS v(body, starts, due)
WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;

COMMIT;
