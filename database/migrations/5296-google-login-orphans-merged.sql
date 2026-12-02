-- 5296 (2026-12-02) — Fold 12 blank Google-login orphans into the real
-- person each belongs to.
--
-- Owner 12/02 "makes me think we missed more lol" · "yes" (to the cleanup).
-- Until 63842d7c, OAuthController's hand-rolled parser lost given_name, so
-- every brand-new Google sign-in became a person with a last name only, an
-- email and a users row — and skipped the LA name-match link (it needs a
-- first name).  70 such orphans; these 12 are the ones whose Google address
-- unmistakably names a person we have (same last name + first name or
-- near-identical address, or the address is on that person's LA record):
--
--   A. the real person has NO login yet → the orphan's users row moves over
--      (the login they already hold then opens the real person):
--        22804 → 22802 Mark Vasyliev     (markvasyliev11; LA U16, locked out)
--        22468 → 22454 Aleisha Zanini    (aleishazanini)
--        22679 → 22368 Tasha Blakeney    (tashablakeney72)
--        22395 → 13629 Mel Velasquez     (address is on LA user 52823613, Mel Velasquez)
--   B. a SECOND Google account of someone who already has a login → the
--      address joins the real person (OAuth's email fast path then signs
--      that account into the real login), the orphan users row goes, and
--      anything it authored is re-pointed to the real login:
--        22390 → 22299 Justin Figueroa   (justinjesus7772 vs …7771)
--        22401 → 22311 Dylan Martinez    (dylandmr22 vs dylandmr4339)
--        22750 → 22311 Dylan Martinez    (dylandmr229)
--        22696 → 22443 Fenny Veronica    (veronicafenny60 vs f3nny_81)
--        22654 → 22443 Fenny Veronica    (f3nny81; sent 4 welcomes from it)
--        22653 → 22604 Keila Uvinas      (keilauvinas69)
--        22733 → 22714 Isdira Aybar      (isdiratati vs isdira_aybar)
--        22738 → 22726 Karen Valle       (kvlaunica75 vs kvlaunica37, cf. mig 418)
--
-- Each orphan owns only person_emails + users (+ one push subscription on
-- 22738); a leftover reference makes the persons DELETE fail and the whole
-- migration roll back.  Audit rows in person_merges.  Idempotent: a pair
-- whose orphan is gone or no longer blank is skipped.
DO $$
DECLARE
  pair     int[];
  o        int;  -- orphan
  k        int;  -- kept
  o_uid    int;
  k_uid    int;
  fk       record;
BEGIN
  FOREACH pair SLICE 1 IN ARRAY ARRAY[
      [22804, 22802], [22468, 22454], [22679, 22368], [22395, 13629],
      [22390, 22299], [22401, 22311], [22750, 22311], [22696, 22443],
      [22654, 22443], [22653, 22604], [22733, 22714], [22738, 22726]]
  LOOP
    o := pair[1];  k := pair[2];
    IF NOT EXISTS (SELECT 1 FROM persons WHERE id = o AND COALESCE(first_name, '') = '')
       OR NOT EXISTS (SELECT 1 FROM persons WHERE id = k) THEN
      RAISE NOTICE 'skip % → % (orphan gone / not blank, or kept missing)', o, k;
      CONTINUE;
    END IF;

    INSERT INTO person_merges (kept_person_id, dropped_person_id, dropped_snapshot, merged_by_user_id)
    SELECT k, o, jsonb_build_object(
             'persons',  (SELECT to_jsonb(p) FROM persons p WHERE id = o),
             'children', jsonb_build_object(
               'users',              COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM users t WHERE person_id = o), '[]'::jsonb),
               'person_emails',      COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM person_emails t WHERE person_id = o), '[]'::jsonb),
               'push_subscriptions', COALESCE((SELECT jsonb_agg(to_jsonb(t)) FROM push_subscriptions t WHERE person_id = o), '[]'::jsonb))),
           1;  -- James Breslin (super admin), on whose instruction this ran

    SELECT id INTO o_uid FROM users WHERE person_id = o ORDER BY id LIMIT 1;
    SELECT id INTO k_uid FROM users WHERE person_id = k ORDER BY id LIMIT 1;

    IF o_uid IS NOT NULL AND k_uid IS NULL THEN
      UPDATE users SET person_id = k WHERE id = o_uid;                   -- A
    ELSIF o_uid IS NOT NULL THEN                                          -- B
      FOR fk IN
        SELECT c.conrelid::regclass AS tbl, a.attname AS col
          FROM pg_constraint c
          JOIN pg_attribute a ON a.attrelid = c.conrelid AND a.attnum = ANY (c.conkey)
         WHERE c.contype = 'f' AND c.confrelid = 'users'::regclass
      LOOP
        EXECUTE format('UPDATE %s SET %I = $1 WHERE %I = $2', fk.tbl, fk.col, fk.col)
          USING k_uid, o_uid;
      END LOOP;
      DELETE FROM users WHERE id = o_uid;
    END IF;

    UPDATE person_emails d SET person_id = k, is_primary = false
     WHERE d.person_id = o
       AND NOT EXISTS (SELECT 1 FROM person_emails x
                        WHERE x.person_id = k AND lower(x.email) = lower(d.email));
    DELETE FROM person_emails WHERE person_id = o;

    UPDATE push_subscriptions SET person_id = k WHERE person_id = o;

    DELETE FROM persons WHERE id = o;
    RAISE NOTICE 'merged % → %', o, k;
  END LOOP;
END $$;
