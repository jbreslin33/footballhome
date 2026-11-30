-- 📣 Get fans: the supporters' group elects its own officers (James 11/30: "where we have officers elected for
-- supporters etc").  Elected by the members at a monthly meeting, once a year, with a one-page set of rules the
-- group writes itself — the members' meeting Hub City FC's supporters' trust holds, at our scale.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'6. **They take it over:**',
'6. **Officers, elected by the members** at a monthly meeting, once a year: a **chair** who runs the meetings and speaks for the group to the club, a **secretary** (sign-ups, the chat, the minutes), a **treasurer** if the group handles any money (scarves, banners, trips), and a **capo** who leads the chants on match days. A one-page set of rules, written and voted on by the group. The club gives the room and the dugout end; the group runs itself.
7. **They take it over:**')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
UPDATE proposal_sections s SET body = replace(s.body,
'the name, the leader, the scarf vote,', 'the name, the scarf vote,')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, 'Supporters'' first officers'' election at a monthly meeting (chair, secretary, treasurer if needed, capo) and their one-page rules, before the first April big game',
       (DATE '2027-03-01' + TIME '09:00') AT TIME ZONE 'America/New_York', DATE '2027-03-31', p.todo_category_id, 1, '#projects/get-fans'
  FROM proposals p WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;
COMMIT;
