-- 5348 — 🎯 To do: text the 12/03 lead who wants to coach.
-- Owner 12/04: "make todo to text Erika a recent lead we sent her signups link for her kids but she wants to coach".
-- Lead 194568 (Meta form, 12/03). Name + phone are read from the leads row at apply time, never written
-- here (contacts in DB only). Its own 🎯 box (one category per box, mig 2215); links to #leads; stays until
-- James ticks ✓ Done.
BEGIN;

INSERT INTO todo_categories (name, icon, sort_order)
VALUES ('Leads', '🎯', 16)
ON CONFLICT (name) DO NOTHING;

INSERT INTO person_todos (person_id, title, body, link, category_id)
SELECT 1, 'Text ' || l.name || ' (lead): she wants to coach',
       'Text ' || l.name || ' at ' || l.phone || ' (lead #' || l.id || ', 12/03, best time: afternoon).' || E'\n'
       || '- We sent her the signups link for her kids, but she wants to coach.' || E'\n'
       || '- Reply about coaching: which age group / days, and what comes next.',
       '#leads', c.id
  FROM leads l, todo_categories c
 WHERE l.id = 194568 AND c.name = 'Leads'
   AND NOT EXISTS (SELECT 1 FROM person_todos t WHERE t.person_id = 1 AND t.done_at IS NULL
                     AND t.title = 'Text ' || l.name || ' (lead): she wants to coach');

COMMIT;
