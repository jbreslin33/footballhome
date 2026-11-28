-- 5061 (2026-11-28): every state on the page is in the C++ (owner: "is the c++ in there too for all etc?"). The 7 named
-- design states of hand machines get their enum values (Machines.hpp: pressway 4, arrival 3–4, duel 3–6 — never
-- entered until a rule exists); the 6 design job states the engine never had (duel, intercept, cover, recover, screen,
-- sweep) go — Role replaced them — and their cards move to their homes.
BEGIN;
UPDATE game_engine_terms t SET wire_index = v.w, note = 'in the C++ (Machines.hpp), no rule yet'
  FROM (VALUES ('press_way.sprint_slow', 4), ('press_arrival.side_on', 3), ('press_arrival.step_to_shot', 4),
               ('duel.on_feet', 3), ('duel.tackle', 4), ('duel.shoulder', 5), ('duel.block_path', 6)) v(code, w)
 WHERE t.kind = 'machine_state' AND t.code = v.code;
UPDATE game_machines SET concept_id = 64 WHERE code = 'duel-ways';        -- Win the 1v1 duel
UPDATE game_machines SET concept_id = 20 WHERE code = 'intercept-ways';   -- Read the pass
INSERT INTO game_machine_state_concepts (state_id, concept_id, sort_order)
SELECT s.id, v.cid, v.so FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id, (VALUES (191, 5), (149, 6)) v(cid, so)
 WHERE m.code = 'role' AND s.code = 'third_defender' ON CONFLICT DO NOTHING;   -- Screen the back four, Sweeper behind the line
DELETE FROM game_machine_transitions t USING game_machine_states s, game_machines m
 WHERE m.code = 'player-job' AND s.machine_id = m.id AND s.code IN ('duel','intercept','cover','recover','screen','sweep')
   AND (t.from_state_id = s.id OR t.to_state_id = s.id);
DELETE FROM game_machine_states s USING game_machines m
 WHERE m.code = 'player-job' AND s.machine_id = m.id AND s.code IN ('duel','intercept','cover','recover','screen','sweep');
DELETE FROM game_engine_terms WHERE kind = 'machine_state' AND code IN ('job.duel','job.intercept','job.cover','job.recover','job.screen','job.sweep');
COMMIT;
