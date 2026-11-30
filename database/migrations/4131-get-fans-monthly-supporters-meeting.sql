-- 📣 Get fans: a supporters' meeting once a month at the club (James 11/30: "supporters group meetings" · "like we
-- should have 1x month meetings at the club").  After the first meet-up, the group meets monthly, all year: the
-- Barn when it isn't rented, else the Cabin or the dugout (heaters).  The night is the group's to pick.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'4. **Their own group chat,** so they talk to each other, not just to the club.',
'4. **A meeting once a month at the club,** all year, from the first meet-up on: the Barn when it isn''t rented, otherwise the Cabin or the dugout (it has heaters). The next home games, the chants, banners and flags, the scarf, club news, a player or coach dropping in, anything to vote on. Same night every month, picked by the group.
5. **Their own group chat** between meetings, so they talk to each other, not just to the club.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
UPDATE proposal_sections s SET body = replace(s.body,
'5. **They take it over:**', '6. **They take it over:**')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
UPDATE person_todos t SET body = 'First supporters'' meet-up (watch party in the Barn or a winter indoor game), their group chat, and the night for the monthly meeting at the club'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'First supporters'' meet-up%';
COMMIT;
