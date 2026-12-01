-- 5225: the off-site database backup reports on the sync line (owner 12/01:
-- "we need to report whenever anything is not loading from source to db to
-- screen right?").  It had failed silently every night from 11/24 (GitHub
-- HTTP 500) and 11/27 (2 GB dumps after the coaching-books library hit the
-- unit's timeout).  scripts/backup-offsite.sh beats 'backup_offsite' after
-- each run: ok after a good push, failed with the step on any error, stale
-- after 26 h without a run.  Admin money/member screens only.
INSERT INTO sync_sources (key, label, stale_after_minutes, screens, sort_order, note) VALUES
  ('backup_offsite', 'Off-site backup', 1560, '{members,tuition,payments,finances}', 90,
   'host backup-db.timer 3am → scripts/backup-offsite.sh → GitHub footballhome-backups')
ON CONFLICT (key) DO UPDATE SET label = EXCLUDED.label, stale_after_minutes = EXCLUDED.stale_after_minutes,
  screens = EXCLUDED.screens, sort_order = EXCLUDED.sort_order, note = EXCLUDED.note;
