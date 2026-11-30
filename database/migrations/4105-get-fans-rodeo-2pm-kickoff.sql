-- 📣 Get fans, Option 2: on a rodeo day the latest kickoff is 2 PM (James 11/30: "so 2pm kickoff is latest of
-- day"), the hour the rodeo gates open, with the entrance next to our field ("the rodeo entrance is next to field.
-- rodeo uses field to park on lol").  So the opening act is a game that kicks off by 2 PM: noon to 2 PM puts the
-- second half (or the whole game) in front of the arriving crowd.  Replaces the "one of these has to change" list.

BEGIN;

UPDATE proposal_sections s SET body = replace(replace(replace(s.body,
$o$**The catch: timing and parking.** The rodeo gates open at 2 PM, and the rodeo parks its crowd on our field. A game that ends before the cars come (an 11 AM kickoff) finishes before most of the crowd arrives. To be a real opening act, one of these has to change:
- **Ramiro opens earlier** (noon), with the soccer as the draw, and the crowd watches the second half.
- **Parking moves** off our pitch to another part of the site, so we can play 12 to 2 or 1 to 3 with the crowd arriving.
- **We play a shorter show game** right before the gates, if the leagues won't fit: a youth game, a pickup final, a women's friendly.$o$,
$n$**Timing: kick off by 2 PM.** On a rodeo day the latest kickoff is 2 PM, the hour the gates open; after that the field is the car park. So the opening act is a game between noon and 2 PM:
- **Noon kickoff:** the second half is on as the first of the crowd arrives at the entrance next to the pitch.
- **2 PM kickoff:** the whole game is on while the crowd comes in, if Ramiro's parking can start around the pitch and fill it only after the final whistle. Ask him.
- **11 AM kickoff:** done before most of the crowd is there; fine for the game, weaker as an opening act.
- If a league won't fit a midday Saturday, **a show game** fills the slot: a youth game, a pickup final, a women's friendly.$n$),
'- Earlier gates, or parking off the pitch, on our game days.',
'- Whether a 2 PM game can run with the cars parking around the pitch, or our latest kickoff is earlier on some dates.'),
'("Lighthouse soccer free, 12 PM")', '("Lighthouse soccer free, kickoff 12 PM")')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 2: the opening act for the rodeo';

UPDATE proposal_sections s SET body = replace(s.body,
'On those, we are the opening act if Ramiro opens earlier or moves parking; otherwise we play the Sunday and sell it at Saturday''s rodeo.',
'On those, we are the opening act with a noon to 2 PM kickoff; if a league refuses the Saturday, we play the Sunday and sell it at Saturday''s rodeo.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 3: hybrid';

UPDATE proposal_sections s SET body = replace(s.body,
'|**2 Opening act**|Biggest, from day one|Ramiro''s dates and times|Mostly the rodeo''s|Parking, APSL rules, his say',
'|**2 Opening act**|Biggest, from day one|Ramiro''s dates; kickoff by 2 PM|Mostly the rodeo''s|APSL Saturday rules, his say')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 3: hybrid';

UPDATE person_todos t SET body = replace(t.body, 'earlier gates or parking off the pitch', 'a noon–2 PM kickoff (2 PM latest) with parking around the pitch')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Ramiro:%';

COMMIT;
