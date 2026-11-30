-- 5128 — 📞 FH rings a person every day about a one-off to-do until they tick it; first: Luke's
-- Fishtown therapist call.
--
-- Owner 2026-11-29 (correcting mig 5127): "no i don't call luke lol. its fh calling him lol" · "like it
-- does for attendance and stretching".  So the item is LUKE's (person 3463), given by James, and the
-- TodoCallScheduler phones him at 12 PM each club day from tomorrow (the item exists before today's call
-- time only from tomorrow) until he ticks ✓ Done — then the calls stop for good.
--
--   fh_todo_calls_due   now two kinds:  daily + photo_proof + no photo today  (stretching, as mig 1944)
--                                       one-off (repeat NULL) + not done        (new: call until done)
--                       + call_tier = which todo_call words to speak ('call' / 'call_until_done')
--   James's mig 5127 item (78) is deleted; its 📞 category is renamed for Luke's box.
BEGIN;

CREATE OR REPLACE VIEW fh_todo_calls_due AS
WITH c AS (SELECT (now() AT TIME ZONE 'America/New_York') AS now_local)
SELECT pt.id AS person_todo_id, pt.person_id, pt.body, pt.call_at,
       (c.now_local)::date AS club_day,
       CASE WHEN pt.repeat = 'daily' THEN 'call' ELSE 'call_until_done' END AS call_tier
  FROM person_todos pt, c
 WHERE (SELECT is_on FROM todo_call_policy WHERE id = 1)
   AND pt.call_at IS NOT NULL
   AND c.now_local::time >= pt.call_at
   AND c.now_local::time <  pt.call_at + interval '2 hours'
   AND pt.created_at < ((c.now_local::date + pt.call_at) AT TIME ZONE 'America/New_York')
   AND ( (pt.repeat = 'daily' AND pt.photo_proof
          AND NOT EXISTS (SELECT 1 FROM person_todo_photos ph WHERE ph.person_todo_id = pt.id AND ph.club_day = c.now_local::date))
      OR (pt.repeat IS NULL AND pt.done_at IS NULL) )
   AND NOT EXISTS (SELECT 1 FROM person_todo_calls cl WHERE cl.person_todo_id = pt.id AND cl.club_day = c.now_local::date);

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT v.category, v.label, v.kind, v.tier, v.body, v.cs, v.so FROM (VALUES
  ('To do', 'To-do call: spoken every day until a one-off item is ticked ({first}, {todo})', 'todo_call', 'call_until_done',
   'Hi {first}, this is Football Home with your daily reminder: {todo}. Once you have done it, open the app and tick it Done under To do, and these calls will stop. Thank you.', false, 11),
  ('Event Center', 'To-do: one-off item rung daily until done ({time})', 'event_center', 'todo_call_until', '📞 a call every day at {time} until you tick it', true, 969),
  ('Player sheet', 'To-do tab: one-off item rung daily until done ({time})', 'player_sheet', 'todo_call_until_tag', '📞 call {time} daily until done', true, 974)
) AS v(category, label, kind, tier, body, cs, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = v.kind AND m.tier = v.tier);

DELETE FROM person_todos WHERE person_id = 1 AND body LIKE 'Call Luke Breslin — has he called the therapist%';
UPDATE todo_categories SET name = 'Fishtown therapist' WHERE name = 'Call Luke — Fishtown therapist';

INSERT INTO person_todos (person_id, body, category_id, assigned_by_person_id, call_at)
SELECT 3463, 'Call the therapist in Fishtown',
       (SELECT id FROM todo_categories WHERE name = 'Fishtown therapist'), 1, '12:00'
 WHERE NOT EXISTS (SELECT 1 FROM person_todos WHERE person_id = 3463 AND done_at IS NULL AND body = 'Call the therapist in Fishtown');

COMMIT;
