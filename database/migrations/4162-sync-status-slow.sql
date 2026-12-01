-- 4162 — the sync line's red for "not done after 30 s" says so instead of
-- "failed" (a slow pull that then lands turns the chip green), 12/01.
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', 'Sync line — still running after 30 s (red)', 'sync_status', 'slow', '{source} still syncing after 30 s · last synced {at}', true, 6
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'sync_status' AND m.tier = 'slow');
