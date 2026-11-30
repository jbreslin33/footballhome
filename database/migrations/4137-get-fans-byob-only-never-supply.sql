-- 📣 Get fans: the club never supplies beer — BYOB only, at the supporters' nights as on big-game days (James 11/30:
-- "we would not supply the beer right? because then we have to offer to everyone lol").  Club-supplied beer would
-- have to be free to every 21+ guest (PLCB guidance), so the "or free to every 21+ guest" option comes out.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'**Beer:** bring your own, or if the club or a sponsor puts some out it is free to every guest 21 and over, never tied to joining, a fee or a donation (the PLCB rule in the BYOB section).',
'**Beer: bring your own.** The club never supplies it: club beer would have to be free to every guest 21 and over (the PLCB rule in the BYOB section).')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
UPDATE proposal_sections s SET body = replace(s.body,
'|Open to anyone, free: grill, beer (BYOB, or free to every 21+ guest), a pro game on TV, a short meeting. Bring a friend|',
'|Open to anyone, free: grill, bring your own beer, a pro game on TV, a short meeting. Bring a friend|')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'All the ideas';
UPDATE proposal_sections s SET body = replace(s.body,
'- **We never hand out or sell beer** in the zone (see the law below).',
'- **The club never supplies, hands out or sells beer**, here or at any club event: bring your own, always (see the law below).')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';
UPDATE person_todos t SET body = replace(t.body, '(food, beer, open to anyone)', '(food, bring your own beer, open to anyone)')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'First supporters'' meet-up%';
COMMIT;
