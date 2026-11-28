-- 5060 (2026-11-28): Role is recognised in the engine (MachineId 38, ai/concepts/Recognize — every state has a rule) → ⚙️ Built.
BEGIN;
UPDATE game_machines SET status = 'engine' WHERE code = 'role';
UPDATE game_machine_states SET status = 'engine' WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'role');
UPDATE game_machine_transitions SET status = 'engine' WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'role') AND concept_id IS NULL;
COMMIT;
