-- 5229 — 👧 To do: order the U14 girls' kits.
-- Owner 12/01 (after mig 5228 made ❄️ U14 Girls Travel Winter, team 978): "we need to make kits for the girls" ·
-- "so gonna need to order socks, shorts, shirts". Nothing in the app places orders; this is the reminder. Its own
-- 👧 box (one category per box, mig 2215), links to #kit (girls share the Youth number pool and the existing
-- jersey/shorts/socks items, so handing them out is ticked there). Stays until James ticks ✓ Done.
BEGIN;

INSERT INTO todo_categories (name, icon, sort_order)
VALUES ('Girls kits', '👧', 21)
ON CONFLICT (name) DO NOTHING;

INSERT INTO person_todos (person_id, title, body, link, category_id)
SELECT 1, 'Order U14 girls kits: socks, shorts, shirts',
       $b$Order kits for the new ❄️ U14 Girls Travel Winter team (PPR Indoor starts Sun 1/3/2027).
- Socks, shorts, shirts: how many (roster up to 12), sizes, colours (same blue/white as the boys?).
- When they arrive: give out numbers and tick the items on #kit.$b$,
       '#kit', c.id
  FROM todo_categories c
 WHERE c.name = 'Girls kits'
   AND NOT EXISTS (SELECT 1 FROM person_todos t WHERE t.person_id = 1 AND t.title = 'Order U14 girls kits: socks, shorts, shirts');

INSERT INTO schema_migrations (filename) VALUES ('5229-todo-order-girls-kits.sql') ON CONFLICT DO NOTHING;
COMMIT;
