-- 5297 (2026-12-02) — 🔗 An LA member the sync can't link lands on the
-- to-do list the first time it happens, and ticks itself off once linked.
--
-- Owner 12/02 "yes do the sync skip right?" — after Veysel Tut (mig 5294):
-- he registered + paid in LA on 11/28, but every sync logged
-- "linkLa skipped … dob-mismatch" to the backend log only, so nobody saw
-- that a paying member was off Liga 1, Tuition and the 💵 Prorate box for
-- four days.
--
-- la_sync_skips: one row per LA user the sync skipped while they hold an
-- active-status registration (SPOT_RESERVED / SPOT_PENDING / WAITING_LIST).
-- LaProgramSync calls fh_la_sync_skip() on each such skip and
-- fh_la_sync_resolve_linked() once at the end of each program pass:
--   * first skip  → row + a person_todos item for James (category 🔗,
--     link = the clashing person's sheet when there is one), words from
--     message_templates kind la_sync_skip.
--   * later skips → last_seen_at / reason refreshed, no second to-do.
--   * linked (by the sync or by hand) → resolved_at set, to-do ticked done.
--   * skipped again after being resolved → reopened with a fresh to-do.
BEGIN;

CREATE TABLE IF NOT EXISTS la_sync_skips (
    la_user_id         text PRIMARY KEY,
    la_program_id      bigint,
    la_name            text,
    reason             text NOT NULL,
    conflict_person_id int REFERENCES persons(id) ON DELETE SET NULL,
    todo_id            bigint REFERENCES person_todos(id) ON DELETE SET NULL,
    first_seen_at      timestamptz NOT NULL DEFAULT now(),
    last_seen_at       timestamptz NOT NULL DEFAULT now(),
    resolved_at        timestamptz
);
COMMENT ON TABLE la_sync_skips IS
  'LA members (active-status registration) that PersonLinker::linkLa refused to link, e.g. dob-mismatch. One to-do per episode; resolved when a later sync links them (mig 5297).';

INSERT INTO todo_categories (name, icon, sort_order)
VALUES ('LA not linked', '🔗', 4)
ON CONFLICT (name) DO NOTHING;

INSERT INTO message_templates (category, label, kind, tier, subject, body, client_side, sort_order)
SELECT v.category, v.label, v.kind, v.tier, NULL, v.body, false, v.so FROM (VALUES
  ('LA sync', 'To-do title: LA member not linked ({name})', 'la_sync_skip', 'todo_title',
   '🔗 LA member not linked: {name}', 1),
  ('LA sync', 'To-do body ({name}, {program}, {reason}, {la_user_id})', 'la_sync_skip', 'todo_body',
   '{name} is registered in LeagueApps ({program}, LA user {la_user_id}) but the sync could not link them: {reason}. Until it does they are on no team, not on Tuition and not on the Prorate box. Fix the clash (e.g. the birthdate on their FH profile) and the next sync links them and ticks this off.', 2),
  ('LA sync', 'Reason: birthdate clash ({fh_dob}, {la_dob})', 'la_sync_skip', 'reason_dob',
   'same name as an FH person with a different birthdate (FH {fh_dob}, LA {la_dob})', 3),
  ('LA sync', 'Reason: no name on the LA registration', 'la_sync_skip', 'reason_missing_name',
   'LA has no first/last name on the registration', 4)
) AS v(category, label, kind, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = v.kind AND m.tier = v.tier);

-- Plain words for the raw linker reasons (message_templates; raw text otherwise).
CREATE OR REPLACE FUNCTION fh_la_skip_words(p_reason text) RETURNS text LANGUAGE sql STABLE AS $$
  SELECT COALESCE(
    CASE
      WHEN p_reason LIKE 'dob-mismatch%' THEN
        (SELECT replace(replace(body,
                  '{fh_dob}', COALESCE(substring(p_reason FROM 'persons\.birth_date=([0-9-]+)'), '?')),
                  '{la_dob}', COALESCE(substring(p_reason FROM 'la\.birthDate=([0-9-]+)'), '?'))
           FROM message_templates WHERE kind = 'la_sync_skip' AND tier = 'reason_dob' LIMIT 1)
      WHEN p_reason = 'missing-name' THEN
        (SELECT body FROM message_templates WHERE kind = 'la_sync_skip' AND tier = 'reason_missing_name' LIMIT 1)
    END, p_reason)
$$;

CREATE OR REPLACE FUNCTION fh_la_sync_skip(p_uid text, p_program bigint, p_reason text,
                                           p_conflict int, p_name text)
RETURNS void LANGUAGE plpgsql AS $$
DECLARE
  v_row     la_sync_skips%ROWTYPE;
  v_title   text;
  v_body    text;
  v_program text;
  v_todo    bigint;
  v_owner   CONSTANT int := 1;   -- James (super admin), like every server-made to-do
BEGIN
  IF COALESCE(p_uid, '') = '' THEN RETURN; END IF;
  SELECT * INTO v_row FROM la_sync_skips WHERE la_user_id = p_uid;

  IF FOUND AND v_row.resolved_at IS NULL THEN
    UPDATE la_sync_skips
       SET last_seen_at = now(), reason = p_reason, la_program_id = p_program,
           conflict_person_id = NULLIF(p_conflict, 0), la_name = COALESCE(NULLIF(p_name, ''), la_name)
     WHERE la_user_id = p_uid;
    RETURN;
  END IF;

  SELECT COALESCE(program_name, category) INTO v_program
    FROM leagueapps_programs WHERE program_id = p_program;
  SELECT replace(body, '{name}', COALESCE(NULLIF(p_name, ''), 'LA user ' || p_uid))
    INTO v_title FROM message_templates WHERE kind = 'la_sync_skip' AND tier = 'todo_title' LIMIT 1;
  SELECT replace(replace(replace(replace(body,
           '{name}', COALESCE(NULLIF(p_name, ''), 'LA user ' || p_uid)),
           '{program}', COALESCE(v_program, 'program ' || p_program)),
           '{reason}', fh_la_skip_words(p_reason)),
           '{la_user_id}', p_uid)
    INTO v_body FROM message_templates WHERE kind = 'la_sync_skip' AND tier = 'todo_body' LIMIT 1;

  IF v_title IS NOT NULL AND v_body IS NOT NULL THEN
    INSERT INTO person_todos (person_id, title, body, link, category_id)
    VALUES (v_owner, left(v_title, 80), v_body,
            CASE WHEN COALESCE(p_conflict, 0) > 0 THEN '#person/' || p_conflict END,
            (SELECT id FROM todo_categories WHERE name = 'LA not linked'))
    RETURNING id INTO v_todo;
  END IF;

  INSERT INTO la_sync_skips (la_user_id, la_program_id, la_name, reason, conflict_person_id, todo_id)
  VALUES (p_uid, p_program, NULLIF(p_name, ''), p_reason, NULLIF(p_conflict, 0), v_todo)
  ON CONFLICT (la_user_id) DO UPDATE
     SET la_program_id = EXCLUDED.la_program_id, la_name = EXCLUDED.la_name,
         reason = EXCLUDED.reason, conflict_person_id = EXCLUDED.conflict_person_id,
         todo_id = EXCLUDED.todo_id, first_seen_at = now(), last_seen_at = now(),
         resolved_at = NULL;
END $$;

-- Once per program pass: every open skip whose LA user id now resolves to
-- a person (persons.la_user_id or a person_la_user_ids alias) is linked —
-- whether the sync linked it or someone fixed it by hand.
CREATE OR REPLACE FUNCTION fh_la_sync_resolve_linked() RETURNS int LANGUAGE plpgsql AS $$
DECLARE n int;
BEGIN
  WITH r AS (
    UPDATE la_sync_skips s SET resolved_at = now()
     WHERE s.resolved_at IS NULL
       AND (EXISTS (SELECT 1 FROM persons p WHERE p.la_user_id = s.la_user_id)
            OR EXISTS (SELECT 1 FROM person_la_user_ids a WHERE a.la_user_id::text = s.la_user_id))
    RETURNING s.todo_id)
  UPDATE person_todos t SET done_at = now()
    FROM r WHERE t.id = r.todo_id AND t.done_at IS NULL;
  GET DIAGNOSTICS n = ROW_COUNT;
  RETURN n;
END $$;

INSERT INTO schema_migrations (filename) VALUES ('5297-la-sync-skips-todo.sql') ON CONFLICT DO NOTHING;
COMMIT;
