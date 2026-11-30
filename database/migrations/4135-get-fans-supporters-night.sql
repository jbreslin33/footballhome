-- 📣 Get fans: the monthly meeting is a supporters' night with food and beer, open to anyone, which is itself how
-- the group grows (James 11/30: "i mean just having a 1x month meeting with food and beer lol might drum up members
-- lol").  Beer per the PLCB guidance already in the BYOB section: bring your own, or if the club or a sponsor puts
-- beer out it is free to every 21+ guest, never tied to membership, a fee or a donation.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'4. **A meeting once a month at the club,** all year, from the first meet-up on:',
'4. **A supporters'' night once a month at the club,** open to anyone and free: food on the grill, beer, a pro game on the TV, and a short meeting in the middle. Bring a friend: the night itself is how the group grows. **Beer:** bring your own, or if the club or a sponsor puts some out it is free to every guest 21 and over, never tied to joining, a fee or a donation (the PLCB rule in the BYOB section). Food can be cooked by the group or sold by a truck. All year, from the first meet-up on:')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
UPDATE proposal_sections s SET body = replace(s.body,
'|**A supporters'' ad on Instagram**|',
'|**Supporters'' night, monthly**|Open to anyone, free: grill, beer (BYOB, or free to every 21+ guest), a pro game on TV, a short meeting. Bring a friend|$|In plan (see The supporters'' group)
|**A supporters'' ad on Instagram**|')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'All the ideas';
UPDATE person_todos t SET body = replace(t.body, 'and the night for the monthly meeting at the club', 'and the night for the monthly supporters'' night at the club (food, beer, open to anyone)')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'First supporters'' meet-up%';
COMMIT;
