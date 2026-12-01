-- 4161 — 🟢🟡🔴 sync status line at the top (owner 12/01: "pages should load
-- w/o groupme … then assemble in later" · "failed sync in red with last date
-- synced. syncing in yellow with last successful sync, synced in green with
-- timestamp too" · "this could go at top and show all the things synced").
-- LA-backed pages now draw from the last LeagueApps sync kept in memory and
-- refresh in the background (backend core/Controller.cpp LaCache); the line
-- (frontend components/sync-status.js) says which state each source is in.
-- Tokens: {source} = the source's name (tier source_<key>), {at} = last good sync.
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', v.label, 'sync_status', v.tier, v.body, true, v.ord
  FROM (VALUES
    ('Sync line — source: LeagueApps', 'source_leagueapps', 'LeagueApps',                         1),
    ('Sync line — syncing (yellow)',   'syncing',           '{source} syncing… · last synced {at}', 2),
    ('Sync line — synced (green)',     'ok',                '{source} synced {at}',                 3),
    ('Sync line — failed (red)',       'failed',            '{source} sync failed · last synced {at}', 4),
    ('Sync line — never synced',       'never',             'never',                                5)
  ) AS v(label, tier, body, ord)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'sync_status' AND m.tier = v.tier);

-- Background pulls besides LeagueApps (core/BackgroundSync.h): their names on the line.
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', v.label, 'sync_status', v.tier, v.body, true, v.ord
  FROM (VALUES
    ('Sync line — source: CASA fixtures',  'source_fixtures_casa',  'CASA fixtures',   10),
    ('Sync line — source: APSL fixtures',  'source_fixtures_apsl',  'APSL fixtures',   11),
    ('Sync line — source: PPR fixtures',   'source_fixtures_ppr',   'PPR fixtures',    12),
    ('Sync line — source: TCWSL fixtures', 'source_fixtures_tcwsl', 'TCWSL fixtures',  13),
    ('Sync line — source: game film',      'source_film',           'Game film',       14),
    ('Sync line — source: opponent crests','source_opponent_logos', 'Opponent crests', 15)
  ) AS v(label, tier, body, ord)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'sync_status' AND m.tier = v.tier);
