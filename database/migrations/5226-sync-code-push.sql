-- 5226: the code push to GitHub (systemd/user/git-sync-push.timer, every
-- 10 min) reports on the sync line.  It stopped silently 12/01 09:59–12:54
-- when the user systemd manager restarted (timer fixed to OnCalendar the
-- same day).  scripts/git-sync-push.sh beats 'code_push' every run.
INSERT INTO sync_sources (key, label, stale_after_minutes, screens, sort_order, note) VALUES
  ('code_push', 'Code backup to GitHub', 60, '{members,tuition,payments,finances}', 91,
   'user timer git-sync-push (jbreslin) → scripts/git-sync-push.sh')
ON CONFLICT (key) DO UPDATE SET label = EXCLUDED.label, stale_after_minutes = EXCLUDED.stale_after_minutes,
  screens = EXCLUDED.screens, sort_order = EXCLUDED.sort_order, note = EXCLUDED.note;
