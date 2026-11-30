-- 📣 Get fans: the pre-game fallback order is Barn → Cabin → dugout → tents (James 11/30: "if barn and cabin taken
-- lol we can use dugout. if that is taken then tents").
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'- **If it''s rented:** the pre-game moves to **the Cabin**: smaller, but shaded, with a TV, and the march starts from there. If the Cabin is taken too, a tent by the BYOB zone.',
'- **If it''s rented, in this order:** **the Cabin** (smaller, but shaded), then **the dugout**, then **tents** by the BYOB zone. A TV wherever it lands, and the march starts from there.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The Barn on big-game days';
UPDATE person_todos t SET body = replace(t.body, 'if not, the Cabin (smaller, shaded); a tent only if both are taken', 'if not: the Cabin, then the dugout, then tents')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Barn: check rentals%';
COMMIT;
