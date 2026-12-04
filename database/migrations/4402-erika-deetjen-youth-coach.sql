-- 4402: Owner 12/04: "erika the player who just signed up for women wants to
-- coach youth".  Erika Deetjen (person 22817) — the 12/03 lead who wanted to
-- coach (to-do from mig 5348) — joined Women's 1895 today; she stays a
-- player there and now also coaches youth: the same youth teams every youth
-- coach is on (copied from Sheldon Rhoden's current set at apply time).
-- Her paperwork (SafeSport, PA clearances, concussion) starts 🔴 missing on
-- 👥 Coaches (mig 4401).
INSERT INTO coaches (person_id)
SELECT 22817
 WHERE NOT EXISTS (SELECT 1 FROM coaches WHERE person_id = 22817);

INSERT INTO team_coaches (team_id, coach_id)
SELECT DISTINCT tc.team_id, e.id
  FROM coaches e
  JOIN coaches s ON s.person_id = 22433                      -- Sheldon Rhoden, youth coach
  JOIN team_coaches tc ON tc.coach_id = s.id AND tc.ended_at IS NULL
  JOIN teams t ON t.id = tc.team_id AND t.is_active
  JOIN club_sections cs ON cs.id = t.club_section_id AND cs.code IN ('B', 'G')
 WHERE e.person_id = 22817
   AND NOT EXISTS (SELECT 1 FROM team_coaches x
                    WHERE x.team_id = tc.team_id AND x.coach_id = e.id AND x.ended_at IS NULL);
