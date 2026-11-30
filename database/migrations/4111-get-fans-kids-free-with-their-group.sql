-- 📣 Get fans: the gate rule at big games — kids 12 and under get in free, and so does everyone who comes with
-- them; $10 for adults without kids (James 11/30: "the issue is if we have a youth game at same time it gets
-- confusing" · "could it be if you enter with a child its always free for all?" · "yes 12 and under").  Solves the
-- youth-game-at-the-same-time problem: youth families walk in.  The BYOB zone stays 21+.

BEGIN;

UPDATE proposal_sections s SET body = replace(replace(s.body,
'|**$10 entry**; a presenting sponsor; members, food, giving, merch|',
'|**$10 for adults without kids; kids 12 and under free, and everyone with them**; a presenting sponsor; members, food, giving, merch|'),
'- **$10 tickets** through 🎟 Tickets, sold ahead and at the gate: the forecast and the money. The count a week out sizes the day. Who gets in free (kids, our youth players, members) is a decision below.',
'- **The gate rule:** a child 12 or under with you, and your whole group is in free. No child, $10. "$10 is the adult day out; families are free." Youth families walk in even when a youth game is on at the same time, so nobody at the gate sorts out whose game is whose.
- **Tickets** through 🎟 Tickets: $10 sold ahead and at the gate, free family tickets claimed ahead too, so the count a week out (paid and free) sizes the day.
- **Family seating beside the BYOB zone,** which stays 21+: one parent in the zone, the other with the kids, both watching the game.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Big games:** $10 entry (decided 30 November). Who gets in free: kids under what age, our youth players, members? A family price? And the number of advance tickets that books the band?',
'- **Big games:** $10 for adults without kids; kids 12 and under free, and everyone who comes with them (decided 30 November). Still open: members free too? And the number of advance tickets that books the band?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE proposal_sections s SET body = replace(s.body,
'|**A gate and the BYOB zone** (the plan: $10 at big games)|',
'|**A gate and the BYOB zone** (the plan: $10 at big games, kids 12 and under and their group free)|')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';

UPDATE person_todos t SET body = '🎟 Tickets for every home game: big games $10 for adults without kids, free family tickets (a child 12 or under brings the whole group); free QR tickets on rodeo days; visits counted, "how did you hear?", texts next time with consent'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE '🎟 Tickets for every home game%';
UPDATE person_todos t SET body = replace(t.body, 'big games: who gets in free at $10, family price', 'members free at big games?')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Make the Get fans decisions%';

COMMIT;
