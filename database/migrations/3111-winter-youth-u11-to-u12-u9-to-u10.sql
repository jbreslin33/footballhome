-- 3111 (2026-11-28): winter youth practice groups — U11 into U12, U9 into U10.
--
-- Owner: "put all u11 players on u12 'team' so we can rank them by how many
-- saturday or sunday 'trial' they have showed to and then by total practices
-- made in last 3 weeks" … "do same for u9 put them on u10" … "you can also put
-- angel on u10" … "he is u8".
--
-- Winter groups are practice groups (mig 1416), not teams, and the pairs share
-- every practice and trial already (U11+U12 Mon/Wed/Fri 5:45; U9+U10 4:45;
-- Sat/Sun travel trials tag all of them), so nobody's schedule changes.
-- A move: the old row ends, a new row starts with the same squad status.
-- Trial / practice history is kept — fh_selection_scores counts every team a
-- kid was on, up to the day he left it.
--   ❄️ U11 (946) → ❄️ U12 (940): Denver Brown, Ezra Caraballo, Jhon Sagbaicela,
--      Kamryn Smith, Ahleem Smith, Jurnee Smith, Brandon Velez, Tyreece Woods
--   ❄️ U11 (946) → ❄️ U10 (942): Angel Terrero (22357, age U8)
--   ❄️ U9  (945) → ❄️ U10 (942): Joshua Almaraz, Jamauri Bradham, Nyeem Lee,
--      Gabriel Rivera-Perez, Ethan Almonte
-- Fall teams and travel/all-star rows untouched.  New kids still auto-place by
-- age (fh_youth_fit_team), so a new U11 / U9 lands on 946 / 945 — move by hand.
-- Re-runnable.

BEGIN;

CREATE TEMP TABLE mv ON COMMIT DROP AS
SELECT tp.id AS row_id, tp.person_id, tp.squad_status_id,
       CASE WHEN tp.team_id = 946 AND tp.person_id = 22357 THEN 942
            WHEN tp.team_id = 946 THEN 940
            ELSE 942 END AS dest
  FROM team_persons tp
 WHERE tp.removed_at IS NULL AND tp.team_id IN (946, 945);

INSERT INTO team_persons (team_id, person_id, roster_status_id, squad_status_id)
SELECT m.dest, m.person_id, 1, m.squad_status_id FROM mv m
 WHERE NOT EXISTS (SELECT 1 FROM team_persons x WHERE x.team_id = m.dest AND x.person_id = m.person_id AND x.removed_at IS NULL);

UPDATE team_persons tp SET removed_at = now(), removed_reason = 'winter group merge (mig 3111)'
  FROM mv m WHERE tp.id = m.row_id;

INSERT INTO schema_migrations (filename) VALUES ('3111-winter-youth-u11-to-u12-u9-to-u10.sql') ON CONFLICT DO NOTHING;
COMMIT;
