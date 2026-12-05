-- 5410: a failed (or silent) off-site backup e-mails the owner and puts an item on his to-do list.
--
-- Owner 12/05: "first off we need warning emailed to me and a todo listed if backup fails right?"
-- The off-site database backup failed every night from 12/02 to 12/05 (GitHub HTTP 500) and the only
-- sign was the sync line turning red on four admin screens.  sync_health already knows (the backup
-- script beats 'backup_offsite' ok/failed, and a source that stops beating goes stale after
-- sync_sources.stale_after_minutes).  This adds who is told and how often; the backend's
-- SyncAlertScheduler asks fh_sync_alerts_tick() every few minutes and sends the e-mail.
--   * failing = last run reported an error, OR no good run within stale_after_minutes (26 h for the backup)
--   * one e-mail + one open to-do per failure; while it keeps failing, another e-mail every repeat_hours
--   * good again → the alert is closed and its to-do ticked done by itself
-- Any other sync source can be watched the same way: a sync_alert_policies row + two message_templates rows.

CREATE TABLE IF NOT EXISTS sync_alert_policies (
    key              text PRIMARY KEY REFERENCES sync_sources(key) ON DELETE CASCADE,
    person_id        integer NOT NULL REFERENCES persons(id) ON DELETE CASCADE,   -- who is told
    todo_category_id integer REFERENCES todo_categories(id) ON DELETE SET NULL,
    todo_link        text CHECK (todo_link IS NULL OR todo_link ~ '^#[a-z0-9-]+(/[A-Za-z0-9/_-]+)?$'),
    repeat_hours     integer NOT NULL DEFAULT 24 CHECK (repeat_hours > 0),
    is_on            boolean NOT NULL DEFAULT true,
    note             text
);
COMMENT ON TABLE sync_alert_policies IS
  'mig 5410: which sync_sources tell a person (e-mail + to-do) when they fail or go silent';

CREATE TABLE IF NOT EXISTS sync_alerts (
    id          bigserial PRIMARY KEY,
    key         text NOT NULL REFERENCES sync_sources(key) ON DELETE CASCADE,
    person_id   integer NOT NULL REFERENCES persons(id) ON DELETE CASCADE,
    reason      text NOT NULL,
    todo_id     bigint REFERENCES person_todos(id) ON DELETE SET NULL,
    opened_at   timestamptz NOT NULL DEFAULT now(),
    emailed_at  timestamptz,
    email_ok    boolean,
    email_error text,
    resolved_at timestamptz
);
CREATE INDEX IF NOT EXISTS sync_alerts_open ON sync_alerts (key) WHERE resolved_at IS NULL;
COMMENT ON TABLE sync_alerts IS 'mig 5410: every warning sent about a failing sync source (one row per e-mail)';

INSERT INTO todo_categories (name, icon, sort_order)
SELECT 'Server', '🛟', 1 WHERE NOT EXISTS (SELECT 1 FROM todo_categories WHERE name = 'Server');

INSERT INTO sync_alert_policies (key, person_id, todo_category_id, todo_link, repeat_hours, note)
SELECT 'backup_offsite', 1, (SELECT id FROM todo_categories WHERE name = 'Server'), '#finances', 24,
       'owner 12/05: e-mail + to-do when the nightly off-site database backup fails or stops'
ON CONFLICT (key) DO NOTHING;

-- The words (never in code).  Tokens: {first} {label} {reason} {last_ok} {hours}
INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order)
SELECT 'System', 'Server — off-site backup failed (email)', 'sync_alert', 'backup_offsite',
       '🛟 Football Home: the off-site backup failed',
       E'{first},\n\nThe database backup did not reach GitHub.\n\n'
       || E'What it said: {reason}\nLast good copy off this server: {last_ok} ({hours} hours ago)\n\n'
       || E'Until this is fixed, a server crash loses everything since that copy.\n\n'
       || E'On the server:\n  journalctl -u backup-db -n 40 --no-pager\n  bash scripts/setup/check.sh\n'
       || E'  bash scripts/backup-offsite.sh        (run it again by hand)\n\n'
       || E'This repeats once a day until a backup gets through. The to-do item ticks itself off then.\n',
       true, 900
WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'sync_alert' AND tier = 'backup_offsite');

INSERT INTO message_templates (category, label, kind, tier, subject, body, is_active, sort_order)
SELECT 'System', 'Server — off-site backup failed (to-do item)', 'sync_alert', 'backup_offsite_todo',
       '🛟 Off-site backup is failing',
       E'The database backup did not reach GitHub: {reason}\nLast good copy: {last_ok}.\n'
       || E'On the server: journalctl -u backup-db -n 40, then bash scripts/backup-offsite.sh. '
       || E'This item ticks itself off when a backup gets through.',
       true, 901
WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'sync_alert' AND tier = 'backup_offsite_todo');

-- One call does the bookkeeping; the rows it returns are the e-mails to send now.
CREATE OR REPLACE FUNCTION fh_sync_alerts_tick()
RETURNS TABLE (alert_id bigint, key text, to_email text, first_name text, label text,
               reason text, last_ok text, hours integer)
LANGUAGE plpgsql AS $$
#variable_conflict use_column
DECLARE
    r        record;
    v_todo   bigint;
    v_alert  bigint;
    v_title  text;
    v_body   text;
    v_last   text;
BEGIN
    -- good again: close the alerts, tick their to-dos
    FOR r IN
        SELECT a.id, a.todo_id
          FROM sync_alerts a
          JOIN sync_sources s ON s.key = a.key
          JOIN sync_health h  ON h.key = a.key
         WHERE a.resolved_at IS NULL
           AND h.last_error IS NULL
           AND h.last_ok_at > now() - make_interval(mins => s.stale_after_minutes)
    LOOP
        UPDATE sync_alerts SET resolved_at = now() WHERE id = r.id;
        UPDATE person_todos SET done_at = now() WHERE id = r.todo_id AND done_at IS NULL;
    END LOOP;

    FOR r IN
        SELECT p.key, p.person_id, p.todo_category_id, p.todo_link, s.label AS src_label,
               h.last_ok_at,
               CASE WHEN h.last_error IS NOT NULL THEN h.last_error
                    WHEN h.last_ok_at IS NULL THEN 'it has never run'
                    ELSE 'it has not run since ' || to_char(h.last_ok_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM')
               END AS why,
               pe.first_name,
               (SELECT e.email FROM person_emails e WHERE e.person_id = p.person_id
                 ORDER BY e.is_primary DESC NULLS LAST, e.id LIMIT 1) AS email
          FROM sync_alert_policies p
          JOIN sync_sources s ON s.key = p.key AND s.is_active
          JOIN persons pe     ON pe.id = p.person_id
          LEFT JOIN sync_health h ON h.key = p.key
         WHERE p.is_on
           AND (h.key IS NULL OR h.last_error IS NOT NULL OR h.last_ok_at IS NULL
                OR h.last_ok_at <= now() - make_interval(mins => s.stale_after_minutes))
           AND NOT EXISTS (SELECT 1 FROM sync_alerts a
                            WHERE a.key = p.key AND a.resolved_at IS NULL
                              AND a.opened_at > now() - make_interval(hours => p.repeat_hours))
    LOOP
        v_last := COALESCE(to_char(r.last_ok_at AT TIME ZONE 'America/New_York', 'Dy Mon FMDD, FMHH12:MI AM'), 'never');
        -- the open to-do of an earlier warning about the same failure, else a new one
        SELECT a.todo_id INTO v_todo
          FROM sync_alerts a JOIN person_todos t ON t.id = a.todo_id AND t.done_at IS NULL
         WHERE a.key = r.key AND a.resolved_at IS NULL
         ORDER BY a.id DESC LIMIT 1;
        IF v_todo IS NULL THEN
            SELECT m.subject, m.body INTO v_title, v_body
              FROM message_templates m
             WHERE m.kind = 'sync_alert' AND m.tier = r.key || '_todo' AND m.is_active
             ORDER BY m.id LIMIT 1;
            IF v_body IS NOT NULL THEN
                INSERT INTO person_todos (person_id, title, body, link, category_id)
                VALUES (r.person_id, left(v_title, 80),
                        replace(replace(v_body, '{reason}', r.why), '{last_ok}', v_last),
                        r.todo_link, r.todo_category_id)
                RETURNING id INTO v_todo;
            END IF;
        END IF;
        INSERT INTO sync_alerts (key, person_id, reason, todo_id)
        VALUES (r.key, r.person_id, r.why, v_todo) RETURNING id INTO v_alert;

        alert_id := v_alert; key := r.key; to_email := r.email; first_name := r.first_name;
        label := r.src_label; reason := r.why; last_ok := v_last;
        hours := COALESCE((extract(epoch FROM now() - r.last_ok_at) / 3600)::integer, 0);
        RETURN NEXT;
    END LOOP;
END $$;
COMMENT ON FUNCTION fh_sync_alerts_tick() IS
  'mig 5410: closes alerts whose source is healthy again (ticks the to-do), opens one per failing watched source, returns the e-mails to send (SyncAlertScheduler)';
