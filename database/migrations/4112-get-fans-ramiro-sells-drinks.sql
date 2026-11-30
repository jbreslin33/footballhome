-- 📣 Get fans: on rodeo days Ramiro sells the drinks (James 11/30: "so for rodeo games there would be no byob" ·
-- "ramiro would sell").  No BYOB of ours on rodeo days; his drink sales are the case for a share: our game brings
-- his crowd in earlier, and they buy from his bar while they watch.

BEGIN;

UPDATE proposal_sections s SET body = replace(replace(s.body,
'- Who sells drinks on his days, and how our BYOB fits (or doesn''t) with his vendors and his permits.',
'- **Drinks are his:** Ramiro sells on his days, so no BYOB of ours. Ask for a share of what his bar sells while our game is on (2 to 4 PM): our crowd buys from him.'),
'- **A fee or a share**: we bring his crowd in earlier and keep them longer, which sells his food and drink. Ask what he would pay or share. Nothing assumed.',
'- **A fee or a share**: we bring his crowd in earlier and keep them longer, and they buy his drinks and food while they watch. Ask what he would pay or share. Nothing assumed.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Option 2: the opening act for the rodeo';

UPDATE proposal_sections s SET body = replace(s.body,
'|His vendors may clash with our BYOB and our food share|',
'|Ramiro sells the drinks: no BYOB of ours that day; a share of his bar is the ask|')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'With or without the rodeo';

UPDATE proposal_sections s SET body = replace(s.body,
'On rodeo days it''s Ramiro''s event and his rules, so no BYOB zone of ours.',
'On rodeo days it''s Ramiro''s event: he sells the drinks, so no BYOB zone of ours. That makes "bring your own" something you only get at our big games.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';

UPDATE person_todos t SET body = replace(t.body, 'a fee or share, who sells drinks and how our BYOB fits', 'a fee or a share of his bar while our game is on (he sells the drinks; no BYOB of ours that day)')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Ramiro:%';

COMMIT;
