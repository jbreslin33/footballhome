-- 📣 Get fans, Option 2: how the parking works on a rodeo day (James 11/30: "rodeo cars would park on the side
-- grass area of main pitch while 11v11 games are being played then when last 11v11 game is over they can use that
-- field too around 4pm").  So a 2 PM kickoff works as the opening act: the cars fill the side grass while we play,
-- and take the pitch after the final whistle, about 4 PM.  Replaces the "ask him" on the 2 PM bullet.

BEGIN;

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **2 PM kickoff:** the whole game is on while the crowd comes in, if Ramiro''s parking can start around the pitch and fill it only after the final whistle. Ask him.',
'- **2 PM kickoff:** the whole game is on while the crowd comes in. The cars park on the side grass beside the main pitch while the 11v11 games are played, and take the pitch itself once the last game is over, about 4 PM. The crowd walks past a live game from the moment the gates open.'),
'- Whether a 2 PM game can run with the cars parking around the pitch, or our latest kickoff is earlier on some dates.',
'- That the cars use the side grass until our last game ends (about 4 PM), then the pitch, on every date we play.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 2: the opening act for the rodeo';

UPDATE person_todos t SET body = replace(t.body, 'a noon–2 PM kickoff (2 PM latest) with parking around the pitch',
                                         'a 2 PM kickoff (latest), cars on the side grass until our last game ends ~4 PM, then the pitch')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Ramiro:%';

COMMIT;
