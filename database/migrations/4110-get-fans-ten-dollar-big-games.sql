-- 📣 Get fans: $10 entry at our big games, rodeo days free (James 11/30: "i am thinking $5 is just too small to
-- generate income" · "its not worth it lol" · "i was thinking $10 for our non rodeo ones").  The big games become
-- the paid days through 🎟 Tickets (mig 1886: LA collects, FH gives the QR and scans); the BYOB zone stays free to
-- enter inside the gate; written confirmation of gate + zone before the first one (PLCB / city to-dos).
-- Who gets in free (kids, youth players, members) is left as a decision; nothing assumed.

BEGIN;

UPDATE proposal_sections s SET body = replace(replace(replace(s.body,
'|**Every other one: a big game**|**Our event.** Everyone there chose to come|Advance tickets or a presenting sponsor for the band; members, per-game sponsors, food, giving, merch; a gate on non-BYOB days|Sundays (APSL''s normal window) or other non-rodeo dates',
'|**Every other one: a big game**|**Our event.** Everyone there chose to come|**$10 entry**; a presenting sponsor; members, food, giving, merch|Sundays (APSL''s normal window) or other non-rodeo dates'),
'- **The forecast:** free QR tickets (or paid on a gate day). The count a week out sizes the day.',
'- **$10 tickets** through 🎟 Tickets, sold ahead and at the gate: the forecast and the money. The count a week out sizes the day. Who gets in free (kids, our youth players, members) is a decision below.'),
'- **BYOB or a gate,** one per game until the PLCB answers. A band on a gate day is the cleanest money day.',
'- **The BYOB zone** inside the gate, free to enter once you''re in. Gate plus zone looks low-risk on the law as read; get it confirmed in writing before the first big game.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

UPDATE proposal_sections s SET body = replace(s.body,
'- **The band:** set the number of advance tickets, or find the presenting sponsor, that pays for the band, stage and sound. Reach it and the band plays; miss it and a DJ does.',
'- **The band:** set the number of $10 advance tickets, or find the presenting sponsor, that pays for the band, stage and sound. Reach it and the band plays; miss it and a DJ does.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

UPDATE proposal_sections s SET body = replace(s.body,
'|**A gate and the BYOB zone**|Low on the law as read; confirm in writing before the first one',
'|**A gate and the BYOB zone** (the plan: $10 at big games)|Low on the law as read; confirm in writing before the first one')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- **Big games:** gate or BYOB on each, and the advance-ticket number that books the band?',
'- **Big games:** $10 entry (decided 30 November). Who gets in free: kids under what age, our youth players, members? A family price? And the number of advance tickets that books the band?'),
'- **The gate:** free entry on BYOB days; a gate on other days; a gate on BYOB days only if the PLCB says yes in writing?',
'- **The gate:** rodeo days free; $10 at big games, with the BYOB zone inside, once the PLCB and the city confirm in writing.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE person_todos t SET body = '🎟 Tickets for every home game: $10 for big games (the LeagueApps product, FH QR, gate scanning), free QR tickets on rodeo days; visits counted, "how did you hear?", texts next time with consent'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Free 🎟 QR tickets%';
UPDATE person_todos t SET body = replace(t.body, 'big games: gate or BYOB', 'big games: who gets in free at $10, family price')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Make the Get fans decisions%';

COMMIT;
