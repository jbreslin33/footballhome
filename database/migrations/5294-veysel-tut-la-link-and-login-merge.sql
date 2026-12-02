-- 5294 (2026-12-02) — Veysel Tut: LA birthdate + LA link, and his Google
-- login folded into his one person row.
--
-- Owner 12/02: "veysel tut why is he not auto put on liga 1 like all new
-- men?" · "veysel not showing in tuiton" · "veysel tut is in la" · "yes do it".
--
-- He registered Men's Club 1893 Membership on 2026-11-28 21:02 ET (LA user
-- 59333892, registration 108599650, SPOT_RESERVED, PAID).  Every LA sync
-- since then logged
--   linkLa skipped userId=59333892: dob-mismatch
--     (persons.birth_date=2005-09-27, la.birthDate=2007-03-09)
-- because person 13293 (from the May CASA roster import) carried a 2005
-- birthdate.  Unlinked = no person_la_memberships row, so no Liga 1
-- auto-add, no Tuition line, no 💵 Prorate box.  LA is the source of truth
-- for membership (CONVENTIONS.md) and the date he typed himself, so the
-- CASA date gives way.
--
-- Separately, his Google sign-in on 2026-12-01 created a blank orphan
-- (22811, last name "Tut" only) holding users 290 and his gmail — same
-- split as 418.  users 290 + the email move to 13293 (which has neither),
-- the orphan goes, and his existing JWT then resolves to 13293.
--
-- After this the next LA sync links 59333892 by la_user_id and opens his
-- membership.  Idempotent.
DO $$
DECLARE
  kept  CONSTANT int := 13293;
  drop_ CONSTANT int := 22811;
BEGIN
  IF NOT EXISTS (SELECT 1 FROM persons WHERE id = kept) THEN
    RAISE NOTICE 'kept person % missing — skipping', kept;
    RETURN;
  END IF;

  -- 1. LA birthdate + LA user id on the kept row.
  UPDATE persons
     SET birth_date = DATE '2007-03-09',
         la_user_id = '59333892',
         updated_at = now()
   WHERE id = kept
     AND (birth_date IS DISTINCT FROM DATE '2007-03-09'
          OR la_user_id IS DISTINCT FROM '59333892')
     AND NOT EXISTS (SELECT 1 FROM persons o WHERE o.la_user_id = '59333892' AND o.id <> kept);

  -- 2. Fold the Google-login orphan in, if still there.
  IF NOT EXISTS (SELECT 1 FROM persons WHERE id = drop_) THEN
    RAISE NOTICE 'orphan % already gone — merge skipped', drop_;
    RETURN;
  END IF;
  IF EXISTS (SELECT 1 FROM persons WHERE id = drop_ AND COALESCE(first_name, '') <> '') THEN
    RAISE NOTICE 'person % is no longer a blank orphan — merge skipped', drop_;
    RETURN;
  END IF;

  INSERT INTO person_merges (kept_person_id, dropped_person_id, dropped_snapshot, merged_by_user_id)
  SELECT kept, drop_,
         jsonb_build_object(
           'persons',  (SELECT to_jsonb(p) FROM persons p WHERE id = drop_),
           'children', jsonb_build_object(
             'users',         COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM users t WHERE person_id = drop_), '[]'::jsonb),
             'person_emails', COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM person_emails t WHERE person_id = drop_), '[]'::jsonb)
           )),
         1;  -- James Breslin (super admin), on whose instruction this ran

  UPDATE users SET person_id = kept
   WHERE person_id = drop_
     AND NOT EXISTS (SELECT 1 FROM users WHERE person_id = kept);

  UPDATE person_emails d SET person_id = kept
   WHERE d.person_id = drop_
     AND NOT EXISTS (SELECT 1 FROM person_emails k
                      WHERE k.person_id = kept AND lower(k.email) = lower(d.email));

  -- Anything left on the orphan (a duplicate email) goes with it.
  DELETE FROM person_emails WHERE person_id = drop_;
  IF EXISTS (SELECT 1 FROM users WHERE person_id = drop_) THEN
    RAISE EXCEPTION 'users row still on % — kept % already has a login', drop_, kept;
  END IF;
  DELETE FROM persons WHERE id = drop_;
END $$;
