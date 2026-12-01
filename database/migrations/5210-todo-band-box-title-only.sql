-- 5210 — ✅ To do band boxes: just the title + Open ›.
--
-- Owner 2026-12-01: "the todo list should just have a title the definiation should come on 'Open'" ·
-- "right now it takes up too much space" · "still huge lol".  The 🚦 band box joined every due item's
-- whole body ("✅ 📣 Get fans — Send the PLCB … · Ask the city … · …"), a wall of text on every page.
-- Now the box is its category's name ("✅ 📣 Get fans"), or "✅ To do" for the plain box; the items and
-- their words are in the popup that Open › shows (titles only there too, mig 5205).
BEGIN;

UPDATE message_templates SET body = '✅ {cat}'
 WHERE kind = 'event_center' AND tier = 'seg_todo_cat' AND body = '✅ {cat} — {list}';
UPDATE message_templates SET body = '✅ To do'
 WHERE kind = 'event_center' AND tier = 'seg_todo' AND body = '✅ To do — {list}';

COMMIT;
