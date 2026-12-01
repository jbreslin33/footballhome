-- 4165 — every source → DB → screen path reports on the sync line, the
-- scheduled jobs too (owner 12/01: "we need to report whenever anything is
-- not loading from source to db to screen right?").
--
-- sync_sources: what pulls on its own clock, what it's called on the line,
-- how long without a check counts as stopped, and which screens it feeds
-- (navigation keys).  sync_health: each job's heartbeat — fh_sync_beat()
-- after every pass (backend jobs call it; host jobs reach it through
-- triggers on the stamps they already write).  GET /api/sync/health?screen=
-- reads both; frontend components/sync-status.js shows 🟢 / 🔴.
CREATE TABLE IF NOT EXISTS sync_sources (
    key                 text PRIMARY KEY,
    label               text NOT NULL,
    stale_after_minutes integer NOT NULL,
    screens             text[] NOT NULL DEFAULT '{}',
    is_active           boolean NOT NULL DEFAULT true,
    sort_order          integer NOT NULL DEFAULT 0,
    note                text
);

CREATE TABLE IF NOT EXISTS sync_health (
    key             text PRIMARY KEY REFERENCES sync_sources(key),
    last_checked_at timestamptz,
    last_ok_at      timestamptz,
    last_error      text,
    updated_at      timestamptz NOT NULL DEFAULT now()
);

CREATE OR REPLACE FUNCTION fh_sync_beat(p_key text, p_ok boolean, p_error text) RETURNS void
LANGUAGE sql AS $$
    INSERT INTO sync_health (key, last_checked_at, last_ok_at, last_error, updated_at)
    SELECT p_key, now(), CASE WHEN p_ok THEN now() END, CASE WHEN p_ok THEN NULL ELSE p_error END, now()
     WHERE EXISTS (SELECT 1 FROM sync_sources s WHERE s.key = p_key)
    ON CONFLICT (key) DO UPDATE SET
        last_checked_at = now(),
        last_ok_at      = CASE WHEN p_ok THEN now() ELSE sync_health.last_ok_at END,
        last_error      = CASE WHEN p_ok THEN NULL ELSE p_error END,
        updated_at      = now();
$$;

INSERT INTO sync_sources (key, label, stale_after_minutes, screens, sort_order, note) VALUES
  ('la_memberships', 'LeagueApps members', 15,
   '{members,rosters,teams,youth-roster,person,onboarding,tuition,payments,event-center,rsvp-eligibility,people-workbench}', 1,
   'backend LaSyncScheduler, every 5 min'),
  ('la_payments', 'LA payments', 15,
   '{tuition,payments,finances,fines,person,reports,balance}', 2,
   'backend LaSyncScheduler → PersonPayments::syncFromLa, every 5 min'),
  ('la_reconcile', 'LA deleted-payment check', 720,
   '{tuition,payments,finances}', 3,
   'backend LaSyncScheduler → reconcileFromLa, self-throttled to every few hours'),
  ('tickets', 'Ticket orders', 15, '{tickets}', 4, 'backend TicketOrderSync loop, every 5 min'),
  ('gcal', 'Google Calendar', 15, '{event-center,event,game-center,practice,player-calendar}', 5,
   'host gcal-sync.timer every 5 min (trigger on gcal_calendars.last_synced_at); on-open pulls report on the line too'),
  ('casa_insta', 'CASA Instagram scores', 1560, '{casa,casa-scores}', 6,
   'host casa-insta-scores.timer (trigger on casa_insta_runs)')
ON CONFLICT (key) DO NOTHING;

-- Host job: gcal-sync.js stamps each calendar after a good pull.
CREATE OR REPLACE FUNCTION fh_sync_beat_gcal() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    IF NEW.last_synced_at IS DISTINCT FROM OLD.last_synced_at THEN
        PERFORM fh_sync_beat('gcal', true, NULL);
    END IF;
    RETURN NEW;
END $$;
DROP TRIGGER IF EXISTS trg_sync_beat_gcal ON gcal_calendars;
CREATE TRIGGER trg_sync_beat_gcal AFTER UPDATE OF last_synced_at ON gcal_calendars
    FOR EACH ROW EXECUTE FUNCTION fh_sync_beat_gcal();

-- Host job: casa-insta-scores.js finishes a run (problem = what went wrong).
CREATE OR REPLACE FUNCTION fh_sync_beat_casa_insta() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    IF NEW.finished_at IS NOT NULL AND (TG_OP = 'INSERT' OR OLD.finished_at IS NULL) THEN
        PERFORM fh_sync_beat('casa_insta', NEW.problem IS NULL OR NEW.problem = '', NEW.problem);
    END IF;
    RETURN NEW;
END $$;
DROP TRIGGER IF EXISTS trg_sync_beat_casa_insta ON casa_insta_runs;
CREATE TRIGGER trg_sync_beat_casa_insta AFTER INSERT OR UPDATE OF finished_at ON casa_insta_runs
    FOR EACH ROW EXECUTE FUNCTION fh_sync_beat_casa_insta();

-- Seed from what the host jobs last wrote, so the line is right before their next run.
INSERT INTO sync_health (key, last_checked_at, last_ok_at)
SELECT 'gcal', MIN(last_synced_at), MIN(last_synced_at) FROM gcal_calendars HAVING MIN(last_synced_at) IS NOT NULL
ON CONFLICT (key) DO NOTHING;
INSERT INTO sync_health (key, last_checked_at, last_ok_at, last_error)
SELECT 'casa_insta', r.finished_at, CASE WHEN COALESCE(r.problem,'') = '' THEN r.finished_at END, NULLIF(r.problem,'')
  FROM casa_insta_runs r WHERE r.finished_at IS NOT NULL ORDER BY r.id DESC LIMIT 1
ON CONFLICT (key) DO NOTHING;

-- The line's words for a job that went quiet / has not reported yet.
INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'System', v.label, 'sync_status', v.tier, v.body, true, v.ord
  FROM (VALUES
    ('Sync line — scheduled job stopped (red)', 'stale',  '{source} not checked since {at}', 30),
    ('Sync line — scheduled job not reported',  'unseen', '{source} waiting for first check', 31)
  ) AS v(label, tier, body, ord)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'sync_status' AND m.tier = v.tier);
INSERT INTO sync_health (key, last_checked_at, last_ok_at)
SELECT 'la_reconcile', last_reconciled_at, last_reconciled_at FROM leagueapps_transaction_cursor
 WHERE scope = 'global' AND last_reconciled_at IS NOT NULL
ON CONFLICT (key) DO NOTHING;
