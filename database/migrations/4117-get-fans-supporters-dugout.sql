-- 📣 Get fans: the dugout becomes the supporters' home, the Barn an extra (James 11/30: "honestly the dugout may be
-- the way to go instead of barn even" · "the dugout is shaded and has walls but they only go up like 4 feet. its
-- also right next to security booth so we can keep eye on it lol").  Shaded, low walls (you watch over them), right
-- at the pitch, never rented, next to the security booth: the pre-game, the supporters' section and the natural
-- anchor for the BYOB zone (the booth sees it).  The Barn hosts the after-game when nobody has rented it.

BEGIN;

UPDATE proposal_sections s SET heading = 'The supporters'' dugout (and the Barn)', body = $b$**The dugout is the supporters' home on big-game days.** It is shaded, its walls are only about four feet high so you watch the game over them, it sits right at the pitch, it is never rented out, and it is next to the security booth, so it is easy to keep an eye on.
- **Before:** the supporters gather in the dugout, with pro soccer on a TV if we can get power to it. Premier League games are mostly weekend mornings and middays Eastern time, so a Sunday early-afternoon big game follows straight on. Arriving fans see the supporters there before kickoff.
- **The march:** short and every game: the supporters come out of the dugout together at kickoff, drum and flags, into their stand beside it.
- **During:** the dugout end is the supporters' section, the noise, the scarves.
- **The BYOB zone beside it:** next to the dugout and the security booth, so the booth sees the zone and the ID check. Still away from the youth, the walk-out and the kids' zone (marked on the Field Planner).
- **After:** the Barn, if nobody has rented it: the players come in, Autograph Alley, highlights and the late pro games on the TVs. If it's rented, the after-game stays at the dugout.
- **Our own game on a screen** only for rain or overflow (the Barn or the Cabin, when free), and replays at half-time and after.
- **Drinks** in the dugout and the Barn follow the BYOB zone: our land, we sell and hand out nothing, 21 and over.
**A rental always wins.** Barn rentals are club money, so we never block the Barn for a big game. The dugout means we don't need to.$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The Barn on big-game days';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **The march.** Before every big game the supporters leave the Barn together, after the pre-game watch party, and walk out to their stand with the drum and flags (see The Barn on big-game days). Copied from Detroit City''s Northern Guard, who march from a bar through the streets.',
'- **The march.** Before every big game the supporters gather in the dugout and come out together at kickoff, drum and flags, into their stand beside it (see The supporters'' dugout). Copied in spirit from Detroit City''s Northern Guard, who march from a bar through the streets.'),
'- **The Barn.** Pre-game watch party and the after-game gathering with the players, like Detroit City''s fieldhouse, when no rental has it.',
'- **The Barn.** The after-game gathering with the players, like Detroit City''s fieldhouse, when no rental has it.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'A supporter culture at Lighthouse';

UPDATE proposal_sections s SET body = replace(s.body,
'- **The rest of the event:** the Barn pre-game and the march out of it, the BYOB zone, the walk-out with the youth, kids'' zone, food trucks, Autograph Alley.',
'- **The rest of the event:** the supporters'' dugout and the march out of it, the BYOB zone beside it, the walk-out with the youth, kids'' zone, food trucks, Autograph Alley, the Barn after when it''s free.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Where:** one side of the main pitch with a clear view of the game, near the toilets, away from the youth, the walk-out and the kids'' zone. Marked on the Field Planner.',
'- **Where:** beside the supporters'' dugout and the security booth, with a clear view of the game, near the toilets, away from the youth, the walk-out and the kids'' zone. Marked on the Field Planner.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';

UPDATE person_todos t SET body = 'Barn after big games: check rentals on every big-game date (a rental always wins); if free, the after-game is there, else at the dugout'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Barn: check rentals%';
UPDATE person_todos t SET body = 'Mark the supporters'' dugout and the BYOB zone beside it on the Field Planner (by the security booth, view of the pitch, near the toilets, away from the youth, the walk-out and the kids'' zone); can we get power to the dugout for a TV?'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Mark the BYOB zone on the Field Planner%';
UPDATE person_todos t SET body = replace(t.body, 'Barn TVs: does our subscription', 'TVs (dugout, Barn): does our subscription')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Barn TVs:%';

COMMIT;
