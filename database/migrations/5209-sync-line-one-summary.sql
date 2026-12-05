-- 5209 — sync line = ONE summary (owner 12/01: "LeagueApps synced 8:25am is listed 2x also why only LeagueApps?
-- should it just be Sync in general and if there is a problem then list the specific one the failied?").
-- frontend components/sync-status.js: all fine → "Synced {at}" (oldest last-sync on the page); still pulling →
-- "Syncing… · last synced {at}"; any failure → each failed source by name (tier 'failed') + "+N synced".
-- Tap → every source.  The phone/desktop twin rows (the 2x) are gone.
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', v.label, 'sync_status', v.tier, v.body, true, v.ord
  FROM (VALUES
    ('Sync line — all synced (green)',   'all_ok',      'Synced {at}',                    6),
    ('Sync line — some syncing (yellow)','all_syncing', 'Syncing… · last synced {at}',    7),
    ('Sync line — others fine (after a failure)', 'others_ok', '+{n} synced',            8)
  ) AS v(label, tier, body, ord)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'sync_status' AND m.tier = v.tier);
