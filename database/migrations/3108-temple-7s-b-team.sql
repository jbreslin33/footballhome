-- 3108 (2026-11-28): APSL Temple B filled — 11 men move up from Liga 1 Temple.
--
-- Owner: "b team: masi, sheldon, caleb, sangin, salah, dylan martinez, diego,
-- isaac, lusayo, leo, brian".  Each was on Liga 1 Temple (974, mig 3104);
-- B and C are different levels, so the Liga 1 Temple row ends and an APSL
-- Temple B (975) row starts.  League teams (APSL / Liga 1 / Reserves) are
-- untouched.  Persons:
--   3500 David Masi · 22433 Sheldon Rhoden · 3507 Caleb Rojas
--   3510 Hedayatullah Sangin · 3509 Ali Salah Alshami · 22311 Dylan Martinez
--   22490 Diego Quintero · 22228 Isaac Anderson · 22298 Lusayo Mwakatika
--   3511 Leo Santa · 22427 Brian Ramos-Leiva
-- Re-runnable.

BEGIN;

CREATE TEMP TABLE b_team (person_id int PRIMARY KEY) ON COMMIT DROP;
INSERT INTO b_team VALUES (3500), (22433), (3507), (3510), (3509), (22311), (22490), (22228), (22298), (3511), (22427);

INSERT INTO team_persons (team_id, person_id, roster_status_id)
SELECT 975, b.person_id, 1 FROM b_team b
 WHERE NOT EXISTS (SELECT 1 FROM team_persons x WHERE x.team_id = 975 AND x.person_id = b.person_id AND x.removed_at IS NULL);

UPDATE team_persons SET removed_at = now(), removed_reason = 'moved to APSL Temple B (mig 3108)'
 WHERE team_id = 974 AND removed_at IS NULL AND person_id IN (SELECT person_id FROM b_team);

INSERT INTO schema_migrations (filename) VALUES ('3108-temple-7s-b-team.sql') ON CONFLICT DO NOTHING;
COMMIT;
