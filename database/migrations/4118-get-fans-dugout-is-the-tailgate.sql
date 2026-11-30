-- 📣 Get fans: the dugout IS the tailgate section (James 11/30: "it has benches and heaters" · "it could be like a
-- tailgate section").  Benches, heaters, shade, four-foot walls you watch over, at the pitch, by the security booth:
-- the supporters' home and the BYOB zone in one place, with room beside it when it fills.  Heaters mean power, so
-- a TV is possible (the power question drops from the to-do; the commercial-TV-account check stays).

BEGIN;

UPDATE proposal_sections s SET heading = 'The dugout: tailgate and supporters'' home', body = replace(replace(replace(replace(s.body,
'**The dugout is the supporters'' home on big-game days.** It is shaded, its walls are only about four feet high so you watch the game over them, it sits right at the pitch, it is never rented out, and it is next to the security booth, so it is easy to keep an eye on.',
'**The dugout is our tailgate section and the supporters'' home on big-game days.** It has benches and heaters, it is shaded, its walls are only about four feet high so you watch the game over them, it sits right at the pitch, it is never rented out, and it is next to the security booth, so it is easy to keep an eye on. The heaters make it good for the cold games at the start and end of the season.'),
'with pro soccer on a TV if we can get power to it.',
'with pro soccer on a TV (the heaters mean there is power).'),
'- **The BYOB zone beside it:** next to the dugout and the security booth, so the booth sees the zone and the ID check. Still away from the youth, the walk-out and the kids'' zone (marked on the Field Planner).',
'- **The BYOB zone is the dugout:** bring your own, sit on the benches by the heaters, watch over the wall. 21 and over, wristbands checked at its entrance, the security booth right there. When it fills, the zone runs on along the fence beside it. Away from the youth, the walk-out and the kids'' zone.'),
'- **During:** the dugout end is the supporters'' section, the noise, the scarves.',
'- **During:** the dugout and the stand beside it are the supporters'' end: the noise, the drum, the scarves.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' dugout (and the Barn)';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **Where:** beside the supporters'' dugout and the security booth, with a clear view of the game, near the toilets, away from the youth, the walk-out and the kids'' zone. Marked on the Field Planner.',
'- **Where:** **the dugout**: benches, heaters, shade, four-foot walls to watch the game over, next to the security booth. When it fills, the zone runs on beside it. Away from the youth, the walk-out and the kids'' zone. Marked on the Field Planner.'),
'- **In the zone:** cans and plastic only, no glass; coolers welcome; tables, shade, grills where it''s safe; bins and recycling.',
'- **In the zone:** cans and plastic only, no glass; coolers welcome; the dugout''s benches and heaters; grills outside it where it''s safe; bins and recycling.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';

UPDATE proposal_sections s SET body = replace(s.body,
'|**The BYOB zone**|Our days only: a sectioned-off area with a view of the game, 21+ wristbands, grills and food trucks beside it, open two hours before. "Bring your own. Watch from the grass."|',
'|**The BYOB zone: the dugout**|Our days only: the dugout as the tailgate section (benches, heaters, shade, by the security booth), 21+ wristbands, grills and food trucks beside it, open two hours before. "Bring your own. Watch from the dugout."|')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'All the ideas';

UPDATE proposal_sections s SET body = replace(s.body, '"Bring your own. Watch from the grass."', '"Bring your own. Watch from the dugout."')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans';

UPDATE proposal_sections s SET body = replace(s.body,
'the supporters'' dugout and the march out of it, the BYOB zone beside it,',
'the dugout as tailgate and supporters'' home (the BYOB zone), the march out of it,')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

UPDATE proposal_sections s SET body = replace(s.body, '(see The supporters'' dugout)', '(see The dugout: tailgate and supporters'' home)')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'A supporter culture at Lighthouse';

UPDATE person_todos t SET body = 'Mark the dugout as the BYOB tailgate section on the Field Planner, with where it runs on when it fills (by the security booth, near the toilets, away from the youth, the walk-out and the kids'' zone)'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Mark the supporters'' dugout%';

COMMIT;
