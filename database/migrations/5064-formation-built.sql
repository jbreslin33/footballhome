-- 5064 (2026-11-28): the Formation machines are recognised in the engine (from the side's board layout via the generated
-- gen::kFormations) → ⚙️ Built; a family no sim side plays yet is simply never entered.
BEGIN;
UPDATE game_machines SET status = 'engine' WHERE code = 'formation' OR code LIKE 'formation-%';
UPDATE game_machine_states s SET status = 'engine' FROM game_machines m WHERE m.id = s.machine_id AND (m.code = 'formation' OR m.code LIKE 'formation-%');
COMMIT;
