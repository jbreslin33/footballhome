-- 4163 — every outside source on the sync line (owner 12/01 "hook them all
-- in"): the ones a request pulls inline (watched by path in
-- components/sync-status.js) and Google Calendar (gcal_calendars.last_synced_at).
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', v.label, 'sync_status', v.tier, v.body, true, v.ord
  FROM (VALUES
    ('Sync line — source: GroupMe',          'source_groupme',         'GroupMe',          20),
    ('Sync line — source: weather',          'source_weather',         'Weather',          21),
    ('Sync line — source: league forms sheet','source_sheets_standing', 'League forms sheet', 22),
    ('Sync line — source: carpool maps',     'source_carpool_routing', 'Carpool maps',     23),
    ('Sync line — source: Google Calendar',  'source_gcal',            'Google Calendar',  24)
  ) AS v(label, tier, body, ord)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'sync_status' AND m.tier = v.tier);
