-- 5207 — 🗂 #projects checklist: title only, Open › shows the rest (same as the ✅ To do, mig 5205).
--
-- Owner 2026-12-01 (after 5205 changed only the band popup): "still same" — the project page's
-- To do list showed every item's whole body.  Row = ○/✓ + title + due + [Open ›]; Open unfolds the body.
BEGIN;

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', v.label, 'proposals', v.tier, v.body, true, v.so
  FROM (VALUES ('Project to-do: show the item''s details', 'todo_more', 'Open ›', 990),
               ('Project to-do: hide the item''s details', 'todo_less', 'Close', 991)) v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'proposals' AND m.tier = v.tier);

COMMIT;
