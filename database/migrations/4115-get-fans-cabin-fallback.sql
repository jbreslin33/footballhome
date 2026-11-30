-- 📣 Get fans: when the Barn is rented, the pre-game moves to the Cabin — smaller, but shaded (James 11/30: "if barn
-- not available we could use the cabin its smaller but still shaded etc").  The tent by the BYOB zone becomes the
-- last resort.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'- **If it''s rented:** the pre-game moves outside: a tent by the BYOB zone with one TV, and the march starts from there.',
'- **If it''s rented:** the pre-game moves to **the Cabin**: smaller, but shaded, with a TV, and the march starts from there. If the Cabin is taken too, a tent by the BYOB zone.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The Barn on big-game days';
UPDATE person_todos t SET body = replace(t.body, 'if not, a tent by the BYOB zone', 'if not, the Cabin (smaller, shaded); a tent only if both are taken')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Barn: check rentals%';
COMMIT;
