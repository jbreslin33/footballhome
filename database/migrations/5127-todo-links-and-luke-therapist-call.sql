-- 5127 — ✅ To do: every item can take you to its screen (➡ Open), and James's "call Luke" item.
--
-- Owner 2026-11-29: "youth school flyers should take me to screen for that being made — the todo" ·
-- "all todos should take you to pertinent screen if there is one".
--   person_todos.link   '#<screen>' or '#<screen>/<entity>' (the same hashes the app routes); the
--                       TodoPanel shows ➡ Open on an open item and goes there (navigation.goTo).
--   Backfill: the open owner items get their screens; fh_text_bot_todo now links each 📱 text
--   to the sender's player sheet (#person/<id>/contact) or the 🎯 Leads page.
--
-- Owner 2026-11-29: "call luke breslin on todo starting 12pm starting tomorrow until he calls therapist
-- in Fishtown. Once he says he called this can be shut off 'forever'" · "put it as todo on list screen at
-- top like you do fors safesport etc".  One item on person 1's band, its own 📞 box (one category per box,
-- mig 2215), due from Mon 11/30 12 PM Eastern; not daily-repeat, so it stays red every day until James
-- ticks ✓ Done — that ends it for good.  Link: Luke's player sheet Contact tab (person 3463).
BEGIN;

ALTER TABLE person_todos ADD COLUMN IF NOT EXISTS link text
    CHECK (link IS NULL OR link ~ '^#[a-z0-9-]+(/[A-Za-z0-9/_-]+)?$');

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'Event Center', 'To-do: go to the item''s screen button', 'event_center', 'todo_open', '➡ Open', true, 968
 WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'event_center' AND tier = 'todo_open');

-- Backfill the open owner items.
UPDATE person_todos SET link = '#proposals/turf-mini-pitch'
 WHERE person_id = 1 AND done_at IS NULL AND link IS NULL
   AND category_id = (SELECT id FROM todo_categories WHERE name = 'Mini Pitch proposal');
UPDATE person_todos SET link = '#league-registration'
 WHERE person_id = 1 AND done_at IS NULL AND link IS NULL
   AND category_id = (SELECT id FROM todo_categories WHERE name = 'PPR Indoor 2027 U12');
UPDATE person_todos SET link = '#flyers/youth-schools'
 WHERE person_id = 1 AND done_at IS NULL AND link IS NULL
   AND category_id = (SELECT id FROM todo_categories WHERE name = 'Youth school flyers');
-- 📱 texts already waiting: sender's sheet, else Leads.
UPDATE person_todos pt SET link = CASE WHEN it.person_id IS NOT NULL THEN '#person/' || it.person_id || '/contact'
                                       WHEN it.lead_id IS NOT NULL THEN '#leads' END
  FROM phone_inbound_texts it
 WHERE it.todo_id = pt.id AND pt.link IS NULL AND pt.done_at IS NULL;

-- New 📱 text to-dos carry the link too (body unchanged from mig 3100).
CREATE OR REPLACE FUNCTION fh_text_bot_todo(p_inbound_id bigint, p_why text) RETURNS bigint
LANGUAGE plpgsql AS $$
DECLARE
    v_in   phone_inbound_texts%ROWTYPE;
    v_pol  text_bot_policy%ROWTYPE;
    v_name text;
    v_todo bigint;
BEGIN
    SELECT * INTO v_in FROM phone_inbound_texts WHERE id = p_inbound_id;
    SELECT * INTO v_pol FROM text_bot_policy WHERE id = 1;
    IF v_in.lead_id IS NOT NULL THEN
        SELECT COALESCE(NULLIF(btrim(name), ''), 'Lead #' || id) INTO v_name FROM leads WHERE id = v_in.lead_id;
    ELSE
        SELECT btrim(COALESCE(first_name, '') || ' ' || COALESCE(last_name, '')) INTO v_name FROM persons WHERE id = v_in.person_id;
    END IF;
    INSERT INTO person_todos (person_id, body, category_id, link)
    VALUES (v_pol.owner_person_id,
            replace(replace(replace(replace(fh_text_bot_copy('todo'),
                '{name}', COALESCE(NULLIF(v_name, ''), v_in.from_digits)),
                '{kind}', COALESCE(fh_text_bot_copy('kind_' || v_in.who_kind), v_in.who_kind)),
                '{body}', left(v_in.body, 300)),
                '{why}', COALESCE(NULLIF(p_why, ''), '—')),
            v_pol.todo_category_id,
            CASE WHEN v_in.person_id IS NOT NULL THEN '#person/' || v_in.person_id || '/contact'
                 WHEN v_in.lead_id IS NOT NULL THEN '#leads' END)
    RETURNING id INTO v_todo;
    UPDATE phone_inbound_texts SET state = 'todo', action = COALESCE(action, 'todo'), why = COALESCE(why, p_why),
                                   todo_id = v_todo, decided_at = COALESCE(decided_at, now())
     WHERE id = p_inbound_id;
    RETURN v_todo;
END $$;

-- 📞 Call Luke until he has called the Fishtown therapist.
INSERT INTO todo_categories (name, icon, sort_order)
SELECT 'Call Luke — Fishtown therapist', '📞', 3
 WHERE NOT EXISTS (SELECT 1 FROM todo_categories WHERE name = 'Call Luke — Fishtown therapist');

INSERT INTO person_todos (person_id, body, remind_at, category_id, assigned_by_person_id, link)
SELECT 1,
       'Call Luke Breslin — has he called the therapist in Fishtown yet? Call him every day from 12 PM until he says he has; then tick ✓ Done and this ends for good.',
       '2026-11-30 12:00:00 America/New_York',
       (SELECT id FROM todo_categories WHERE name = 'Call Luke — Fishtown therapist'),
       1, '#person/3463/contact'
 WHERE NOT EXISTS (SELECT 1 FROM person_todos WHERE person_id = 1 AND done_at IS NULL AND body LIKE 'Call Luke Breslin — has he called the therapist%');

COMMIT;
