-- 📣 Get fans: a to-do to start the supporters' group now (James 11/30: "add a todo for supporters group").  The
-- existing supporters' items start in January; this one is for December: the first few by personal ask, who could
-- lead it, the date of the first supporters' night.
BEGIN;
INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, 'Start the supporters'' group now: ask the first few in person (players'' friends, families, workmates), pick who could lead it, and set the date of the first supporters'' night at the club (bring your own beer)',
       NULL, DATE '2026-12-31', p.todo_category_id, 1, '#projects/get-fans'
  FROM proposals p WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;
COMMIT;
