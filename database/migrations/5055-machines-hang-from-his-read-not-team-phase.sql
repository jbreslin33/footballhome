-- 5055 (2026-11-28): no team brain (mig 5039) — the machines still parented under "Team phase (a summary, nobody obeys
-- it)" hang from each player's OWN read instead: Whose ball is it? (seen while examining out of possession, owner
-- 11/28: "dont hide stuff"). Page structure only; the engine is unchanged.
BEGIN;
UPDATE game_machines m SET parent_state_id = (SELECT s.id FROM game_machine_states s JOIN game_machines pr ON pr.id = s.machine_id
                                               WHERE pr.code = 'possession-read' AND s.code = v.read_state)
  FROM (VALUES ('press-triggers', 'theirs'), ('ip-team-ways', 'ours'), ('lose-team', 'theirs-won'),
               ('lose-ways', 'theirs-won'), ('win-ways', 'ours-won')) v(code, read_state)
 WHERE m.code = v.code;
DO $$ BEGIN
  IF EXISTS (SELECT 1 FROM game_machines m JOIN game_machine_states ps ON ps.id = m.parent_state_id
             JOIN game_machines pm ON pm.id = ps.machine_id WHERE pm.code = 'team-phase') THEN
    RAISE EXCEPTION 'a machine still hangs under the team phase';
  END IF;
END $$;
COMMIT;
