-- 📣 Get fans: every APSL home game that isn't on a rodeo day is a big game (James 11/30: "i mean any non rodeo
-- apsl game is big game" · "its just we are opening act if we do rodeo day").  Option 3 rewritten: two kinds of
-- APSL home game — rodeo day (opening act, no charge) and big game (ours, the full event, band when advance
-- tickets or a sponsor pay for it); Liga 1, women and youth fold into the big games as festival days where they
-- can.  Replaces the "about one band day a month" shape from mig 4107.

BEGIN;

UPDATE proposal_sections s SET body = $b$**The default: rodeo if possible.** Every APSL home game that can go on a rodeo Saturday goes there, and we are the opening act. **Every other APSL home game is a big game: ours, the full event.**
|APSL home game|What we are|Money|When
|**On a rodeo day**|**The opening act** for the rodeo: thousands walk past a live game on the way in|No charge of our own (it's Ramiro's day). His fee or share if he agrees; scarves and giving if he's fine with it|Every rodeo Saturday a league lets us use, kickoff 2 PM at the latest
|**Every other one: a big game**|**Our event.** Everyone there chose to come|Advance tickets or a presenting sponsor for the band; members, per-game sponsors, food, giving, merch; a gate on non-BYOB days|Sundays (APSL's normal window) or other non-rodeo dates
**Rodeo days: the opening act.** Kick off at 2 PM (the latest; noon also works). The cars use the side grass while we play and the pitch after our last game, about 4 PM. The entrance is next to the pitch, so the crowd walks past the game. Every rodeo-goer gets a free-ticket QR code for our next big game.
**Big games: the full event, every time.**
- **The forecast:** free QR tickets (or paid on a gate day). The count a week out sizes the day.
- **The band:** set the number of advance tickets, or find the presenting sponsor, that pays for the band, stage and sound. Reach it and the band plays; miss it and a DJ does.
- **A festival day:** Liga 1, the women and the youth play the same day where their leagues allow, so every family stays for the men.
- **A theme:** 1893 Heritage, a night for one of our players' communities, Youth Day, Fan Appreciation, a derby.
- **The rest of the event:** the supporters' march, the walk-out with the youth, kids' zone, food trucks, the tailgate, Autograph Alley.
- **BYOB or a gate,** one per game until the PLCB answers. A band on a gate day is the cleanest money day.
**Liga 1, the women and the youth** on days without an APSL game: our own home games with the same rituals, the head count and the giving QR code, sized to their crowd.
**Dates.** Big games off rodeo Saturdays and off the music festival hold (June 11–13, 2027).
**A season might run:** Sat April 10, the rodeo opener (APSL at 2 PM, the opening act) · the next APSL home game on a Sunday, a big game · Sat May 29, Memorial Day rodeo · the next one a big game · the same rhythm to October.
**If the rodeo can't fit a game** (a league refuses, or Ramiro says no), that game becomes a big game. Nothing is lost.
|Option|Crowd|Our control|Work|Risk
|**1 Ourselves**|Built from zero|All|All ours|Small crowds at first
|**2 Opening act**|Biggest, from day one|Ramiro's dates; kickoff by 2 PM|Mostly the rodeo's|APSL Saturday rules, his say
|**3 Hybrid, rodeo first**|Rodeo reach + our own big games|Mostly ours|Most|Least: either half works alone$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 3: hybrid, rodeo first (chosen)';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Band days:** which Sundays, and gate or BYOB on each?',
'- **Big games:** gate or BYOB on each, and the advance-ticket number that books the band?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Compare** rodeo Saturdays with our own days, and our big band days with the rest.',
'- **Compare** rodeo days with big games, and big games with a band against those without.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Counting the crowd';

UPDATE person_todos t SET body = replace(replace(t.body,
  'Pick the band days (Sundays off rodeo Saturdays and the June 11–13 festival) once the schedules are out',
  'Mark every APSL home game: rodeo day (opening act) or big game; big games off rodeo Saturdays and the June 11–13 festival'),
  'Band days: price a band, stage and sound; set the advance-ticket number; find a presenting sponsor',
  'Big games: price a band, stage and sound; set the advance-ticket number; find presenting sponsors')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id;
UPDATE person_todos t SET body = replace(t.body, 'band days and gate-or-BYOB', 'big games: gate or BYOB')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Make the Get fans decisions%';
UPDATE person_todos t SET body = replace(t.body, 'our own band day', 'a big game with a band')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Ask the city whether%';

COMMIT;
