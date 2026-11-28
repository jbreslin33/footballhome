-- 5046 (2026-11-28): machine sync §6 step 2 (docs/machine-sync-plan.md §11) — the 6 machines and 41 states off
-- the ONE engine_code shape move onto it: a machine's engine_code is an engine machine name, a state's is
-- <machine>.<leaf> and an engine machine-state name. The layers that are not MachineIds (on-ball decisions, keeper,
-- job, team phase, eyes, marking steps) get naming rows (kind machine / machine_state, wire_index NULL on the
-- machine — never a row in the panel's MachineId list); each state row keeps the source term's wire number for
-- traceability. The wire frames still send what they send; only names change. Owner 11/28: "ok continue".
BEGIN;
CREATE TEMP TABLE sync_map (mcode text, old_ec text, new_ec text, src_kind text) ON COMMIT DROP;
INSERT INTO sync_map
SELECT m.code, s.engine_code,
       CASE m.code WHEN 'decisions-on_ball' THEN 'on_ball.' || s.code
                   WHEN 'decisions-keeper'  THEN 'keeper.' || CASE s.code WHEN 'keeper_punt' THEN 'punt' WHEN 'keeper_pos' THEN 'position' WHEN 'keeper_dive' THEN 'dive' ELSE s.code END
                   WHEN 'player-job'        THEN 'job.' || s.code
                   WHEN 'team-phase'        THEN 'phase.' || s.code
                   WHEN 'eyes'              THEN 'eyes.' || s.code
                   WHEN 'marking-steps'     THEN 'mark_step.' || s.code END,
       CASE m.code WHEN 'decisions-on_ball' THEN 'decision' WHEN 'decisions-keeper' THEN 'decision'
                   WHEN 'player-job' THEN 'state' WHEN 'team-phase' THEN 'phase' END
  FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id
 WHERE m.code IN ('decisions-on_ball', 'decisions-keeper', 'player-job', 'team-phase', 'eyes', 'marking-steps')
   AND s.engine_code IS NOT NULL;

-- naming rows: the six machines
INSERT INTO game_engine_terms (kind, code, title, note, sort_order, wire_index, parent, definition) VALUES
 ('machine', 'on_ball',   'On the ball: what does he do with it?', 'naming row (not a MachineId): ai/Orders Why — the on-ball decision', 101, NULL, NULL, 'What he chooses with the ball at his feet.'),
 ('machine', 'keeper',    'Keeper: where and what?',               'naming row (not a MachineId): ai/Orders Why — the keeper decision',  102, NULL, NULL, 'The goalkeeper''s position, dive or long kick.'),
 ('machine', 'job',       'What is his job right now?',            'naming row (not a MachineId): ai/Players PlayerState (STATES frame)', 103, NULL, NULL, 'Exactly one job at a time.'),
 ('machine', 'phase',     'Team phase',                            'naming row (not a MachineId): ai/TeamPhase Phase (PHASE frame)',     104, NULL, NULL, 'A summary of the players'' own reads.'),
 ('machine', 'eyes',      'Where is he looking?',                  'naming row (not a MachineId): concepts/Marking Eyes',                105, NULL, NULL, 'The ball, his man, or both.'),
 ('machine', 'mark_step', 'Marking his man: which step?',          'naming row (not a MachineId): concepts/Marking MarkStep',            106, NULL, NULL, 'The steps of marking his man.');
-- naming rows: every state, titled like the engine term it stands for (else the page's title)
INSERT INTO game_engine_terms (kind, code, title, note, sort_order, wire_index, parent, definition)
SELECT 'machine_state', mp.new_ec, coalesce(t.title, s.title), 'naming row: was ' || mp.old_ec, s.sort_order, t.wire_index,
       split_part(mp.new_ec, '.', 1), t.definition
  FROM sync_map mp
  JOIN game_machines m ON m.code = mp.mcode
  JOIN game_machine_states s ON s.machine_id = m.id AND s.engine_code = mp.old_ec
  LEFT JOIN game_engine_terms t ON t.kind = mp.src_kind AND t.code = mp.old_ec;

UPDATE game_machine_states s SET engine_code = mp.new_ec
  FROM sync_map mp JOIN game_machines m ON m.code = mp.mcode
 WHERE s.machine_id = m.id AND s.engine_code = mp.old_ec;
UPDATE game_machines SET engine_code = v.ec
  FROM (VALUES ('decisions-on_ball', 'on_ball'), ('decisions-keeper', 'keeper'), ('player-job', 'job'),
               ('team-phase', 'phase'), ('eyes', 'eyes'), ('marking-steps', 'mark_step')) v(code, ec)
 WHERE game_machines.code = v.code;
COMMIT;
