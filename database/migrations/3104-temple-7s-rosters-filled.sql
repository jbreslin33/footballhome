-- 3104 (2026-11-28): Temple 7v7 rosters filled — 14 on APSL Temple, every
-- other man on Liga 1 Temple.
--
-- Owner: "put all in liga Temple team. leave roster alone for now. except the
-- following put in apsl temple. Fletcher, gian, tolu, evan, owen, oladele,
-- som, luke, victor, andy, amir, mars, lucca, soumah".
--
-- "All" = every active man on APSL (35), APSL Reserves (938) or Liga 1 (120),
-- the same pool mig 2251 used for U23 / Puerto Rico (Reserves and Inactive
-- rows included).  Each gets a SECOND team row; nobody leaves his league
-- team and no league roster status changes ("leave roster alone").
-- roster_status_id 1 = Not on Roster, as in 2251 (internal squads).
--
-- APSL Temple (959) — persons, all on APSL today:
--   1361 Christopher Fletcher · 14454 Gian Maldonado · 22598 Tolu Asekun-Masha
--   22589 Evan Watson · 3477 Owen Magee · 3480 John Oladele · 10878 Som Safavi
--   3463 Luke Breslin · 22301 Victor Baidal · 3498 Andy Hizdri · 1275 Amir Khan
--   22445 Mars Milligan · 22698 Lucca Santos · 14496 Issiaga Soumah
-- Liga 1 Temple (974): everyone else in the pool.
-- Re-runnable.

BEGIN;

CREATE TEMP TABLE apsl_temple (person_id int PRIMARY KEY) ON COMMIT DROP;
INSERT INTO apsl_temple VALUES
  (1361), (14454), (22598), (22589), (3477), (3480), (10878),
  (3463), (22301), (3498), (1275), (22445), (22698), (14496);

INSERT INTO team_persons (team_id, person_id, roster_status_id)
SELECT 959, a.person_id, 1 FROM apsl_temple a
 WHERE NOT EXISTS (SELECT 1 FROM team_persons x WHERE x.team_id = 959 AND x.person_id = a.person_id AND x.removed_at IS NULL);

INSERT INTO team_persons (team_id, person_id, roster_status_id)
SELECT DISTINCT 974, tp.person_id, 1
  FROM team_persons tp
 WHERE tp.team_id IN (35, 120, 938) AND tp.removed_at IS NULL
   AND tp.person_id NOT IN (SELECT person_id FROM apsl_temple)
   AND NOT EXISTS (SELECT 1 FROM team_persons x WHERE x.team_id = 974 AND x.person_id = tp.person_id AND x.removed_at IS NULL);

INSERT INTO schema_migrations (filename) VALUES ('3104-temple-7s-rosters-filled.sql') ON CONFLICT DO NOTHING;
COMMIT;
