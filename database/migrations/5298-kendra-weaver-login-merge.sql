-- 5298 (2026-12-02) — Kendra Weaver signs in to herself, so Kennedi's
-- schedule appears.
--
-- Owner 12/02 "ok lets work throught each one to get them onboarded" — Kennedi
-- Smith (22789, U10 Travel, registered 11/15) has never had an RSVP and is 3
-- absences in.  Her parent Kendra Weaver (22790, guardian) got a users row
-- (281) on 11/23 that has never been used; the same day a blank Google-login
-- orphan "∅ Weaver" (22800, users 283) appeared — the given_name parser bug
-- fixed in 63842d7c — and THAT is the login she uses (last seen 11/30).  It
-- opens an empty person: no Kennedi, nothing to RSVP to.
--
-- The used login (283) keeps working: unused 281 goes, 283 moves onto 22790,
-- her Google address joins 22790, the orphan goes.  Her current session then
-- resolves to Kendra → Kennedi.  Idempotent.
DO $$
BEGIN
  IF NOT EXISTS (SELECT 1 FROM persons WHERE id = 22800 AND COALESCE(first_name, '') = '')
     OR NOT EXISTS (SELECT 1 FROM persons WHERE id = 22790) THEN
    RAISE NOTICE 'skip — orphan gone or Kendra missing';
    RETURN;
  END IF;

  INSERT INTO person_merges (kept_person_id, dropped_person_id, dropped_snapshot, merged_by_user_id)
  SELECT 22790, 22800, jsonb_build_object(
           'persons',  (SELECT to_jsonb(p) FROM persons p WHERE id = 22800),
           'children', jsonb_build_object(
             'users',         COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM users t WHERE person_id IN (22790, 22800)), '[]'::jsonb),
             'person_emails', COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM person_emails t WHERE person_id = 22800), '[]'::jsonb))),
         1;  -- James Breslin (super admin), on whose instruction this ran

  DELETE FROM users WHERE person_id = 22790 AND last_seen_at IS NULL AND last_login_at IS NULL;
  UPDATE users SET person_id = 22790
   WHERE person_id = 22800 AND NOT EXISTS (SELECT 1 FROM users WHERE person_id = 22790);

  UPDATE person_emails d SET person_id = 22790, is_primary = false
   WHERE d.person_id = 22800
     AND NOT EXISTS (SELECT 1 FROM person_emails x WHERE x.person_id = 22790 AND lower(x.email) = lower(d.email));
  DELETE FROM person_emails WHERE person_id = 22800;

  DELETE FROM persons WHERE id = 22800;   -- fails (rolls back) if anything still points at it
END $$;

INSERT INTO schema_migrations (filename) VALUES ('5298-kendra-weaver-login-merge.sql') ON CONFLICT DO NOTHING;
