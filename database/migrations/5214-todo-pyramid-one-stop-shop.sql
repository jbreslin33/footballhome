-- 5214 — 🗻 To do: the pyramid as a one-stop shop for every pyramid.
-- Owner 12/01: "need a todo for pyramid" · "why is url this https://footballhome.org/#apsl-pyramid/apsl it should be
-- https://footballhome.org/#pyramid/apsl and like https://footballhome.org/#pyramid/usl and later
-- https://footballhome.org/#pyramid/apsl/england so we can be a cool one stop show for that".
-- The URL part shipped with this (frontend: #pyramid/<league>, old #apsl-pyramid links still land). The item is the
-- rest: other countries' pyramids under the same address. Its own 🗻 box (one category per box, mig 2215); stays
-- until James ticks ✓ Done.
BEGIN;

INSERT INTO todo_categories (name, icon, sort_order)
VALUES ('Pyramid', '🗻', 13)
ON CONFLICT (name) DO NOTHING;

INSERT INTO person_todos (person_id, title, body, link, category_id)
SELECT 1, 'Pyramid: one-stop shop for every country',
       $b$Make #pyramid the one place for football pyramids, not only ours.
- Done 12/01: links read footballhome.org/#pyramid/<league> (#pyramid/apsl, #pyramid/usl …); old #apsl-pyramid links still open.
- Next: other countries under the same address, England first (e.g. #pyramid/england, or #pyramid/apsl/england as asked: pick the shape).
- Then: which countries next, and where their tables come from.$b$,
       '#pyramid', c.id
  FROM todo_categories c
 WHERE c.name = 'Pyramid'
   AND NOT EXISTS (SELECT 1 FROM person_todos t WHERE t.person_id = 1 AND t.title = 'Pyramid: one-stop shop for every country');

COMMIT;
