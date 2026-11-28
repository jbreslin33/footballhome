-- 5045 (2026-11-28): Pass 1 (owner: "build it with your best judgment and then i can critique") — the State
-- machines tab's Shape + transition proposals in the engine AS RECOGNITIONS (they label each player; nothing in the
-- sim reads them; ctest 31/31, goldens unchanged). MachineId 13 shape, 14 just lost (counter-press or drop),
-- 15 just lost (what he does), 16 just won (strike or keep). States the engine cannot recognise yet stay ✏️.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('machine_shape', 'game/src/ai/concepts/Machines.cpp', 1, 'PlayerMachines::update', 'PlayerMachines', 'state machines pass 1 11/28', 'individual', 'His Shape machine: which of his side''s shapes he is in, from his own read — our shape, the block, spreading (just won), getting back (just lost), our restart, their restart. Never asleep once he has a read.', 'unnamed', NULL, true, true),
 ('machine_just_lost', 'game/src/ai/concepts/Machines.cpp', 1, 'PlayerMachines::update', 'PlayerMachines', 'state machines pass 1 11/28', 'individual', 'Just lost it: the nearest man near the ball wins it straight back, the second man going at it counter-presses, a man ahead of the ball running back recovers from ahead.', 'concept', (SELECT id FROM game_concepts WHERE title = 'Win it straight back'), true, true),
 ('machine_just_lost_ways', 'game/src/ai/concepts/Machines.cpp', 1, 'PlayerMachines::update', 'PlayerMachines', 'state machines pass 1 11/28', 'individual', 'Just lost it, what he does: goal-side of the carrier and near without diving in = delay; going to his direct opponent = find your man.', 'concept', (SELECT id FROM game_concepts WHERE title = 'Delay the attack'), true, true),
 ('machine_just_won', 'game/src/ai/concepts/Machines.cpp', 1, 'PlayerMachines::update', 'PlayerMachines', 'state machines pass 1 11/28', 'individual', 'Just won it: ahead of the ball sprinting forward = strike (wide = the empty flank), behind it moving up = escape then push up, spreading sideways = make the pitch big.', 'concept', (SELECT id FROM game_concepts WHERE title = 'Strike within seconds'), true, true),
 ('read_ball_rank', 'game/src/ai/Brain.cpp', 1, 'Brain::think', 'Brain', 'state machines pass 1 11/28', 'individual', 'Each man''s distance to the ball and his rank on his side (1 = nearest outfielder).', 'unnamed', NULL, true, true);

INSERT INTO game_engine_terms (kind, code, title, note, sort_order, wire_index, parent, definition) VALUES
 ('machine', 'shape', 'Shape', 'ai/concepts/Machines — MachineId::Shape (11/28)', 13, 13, NULL, 'Which of his side''s shapes he is in, and so where his spot is.'),
 ('machine', 'just_lost', 'Just lost it: counter-press or drop', 'ai/concepts/Machines — MachineId::JustLost (11/28)', 14, 14, NULL, 'The first seconds after the loss.'),
 ('machine', 'just_lost_ways', 'Just lost it: what he does', 'ai/concepts/Machines — MachineId::JustLostWays (11/28)', 15, 15, NULL, 'The first seconds after the loss, his own part.'),
 ('machine', 'just_won', 'Just won it: strike or keep', 'ai/concepts/Machines — MachineId::JustWon (11/28)', 16, 16, NULL, 'The first seconds after the regain.'),
 ('machine_state', 'shape.in_our_shape', 'In our shape', NULL, 1, 1, 'shape', NULL),
 ('machine_state', 'shape.in_block', 'In the block', NULL, 2, 2, 'shape', NULL),
 ('machine_state', 'shape.spreading', 'Spreading into our shape', NULL, 3, 3, 'shape', NULL),
 ('machine_state', 'shape.getting_back', 'Getting back into the block', NULL, 4, 4, 'shape', NULL),
 ('machine_state', 'shape.our_restart', 'Our restart spot', NULL, 5, 5, 'shape', NULL),
 ('machine_state', 'shape.their_restart', 'Their restart: the Laws'' distance, then his spot', NULL, 6, 6, 'shape', NULL),
 ('machine_state', 'just_lost.win_it_back', 'Win it straight back', NULL, 1, 1, 'just_lost', NULL),
 ('machine_state', 'just_lost.counter_press', 'Counter-press: ball and nearest man', NULL, 2, 2, 'just_lost', NULL),
 ('machine_state', 'just_lost.recover_from_ahead', 'Recover from ahead of the ball', NULL, 3, 3, 'just_lost', NULL),
 ('machine_state', 'just_lost_ways.delay', 'Delay the attack', NULL, 1, 1, 'just_lost_ways', NULL),
 ('machine_state', 'just_lost_ways.find_your_man', 'Find your man', NULL, 2, 2, 'just_lost_ways', NULL),
 ('machine_state', 'just_won.strike', 'Strike within seconds', NULL, 1, 1, 'just_won', NULL),
 ('machine_state', 'just_won.empty_flank', 'Run out to the empty flank', NULL, 2, 2, 'just_won', NULL),
 ('machine_state', 'just_won.escape_push_up', 'Escape, then push up', NULL, 3, 3, 'just_won', NULL),
 ('machine_state', 'just_won.make_big', 'Make the pitch big', NULL, 4, 4, 'just_won', NULL);

-- 🔀 State machines tab: the machines and the states the engine now recognises flip to ⚙️.
UPDATE game_machines SET status = 'engine', engine_code = v.ec
  FROM (VALUES ('decisions-hold_block', 'shape'), ('lose-team', 'just_lost'), ('lose-ways', 'just_lost_ways'), ('win-ways', 'just_won')) v(code, ec)
 WHERE game_machines.code = v.code;
UPDATE game_machine_states s SET status = 'engine', engine_code = v.ec
  FROM (VALUES ('decisions-hold_block', 'in_our_shape', 'shape.in_our_shape'), ('decisions-hold_block', 'in_block', 'shape.in_block'),
               ('decisions-hold_block', 'spreading', 'shape.spreading'), ('decisions-hold_block', 'getting_back', 'shape.getting_back'),
               ('decisions-hold_block', 'our_restart', 'shape.our_restart'), ('decisions-hold_block', 'their_restart', 'shape.their_restart'),
               ('lose-team', 'c16', 'just_lost.win_it_back'), ('lose-team', 'c250', 'just_lost.counter_press'), ('lose-team', 'c49', 'just_lost.recover_from_ahead'),
               ('lose-ways', 'c0', 'just_lost_ways.delay'), ('lose-ways', 'c50', 'just_lost_ways.find_your_man'),
               ('win-ways', 'c135', 'just_won.strike'), ('win-ways', 'c198', 'just_won.empty_flank'), ('win-ways', 'c141', 'just_won.escape_push_up'), ('win-ways', 'c52', 'just_won.make_big')) v(mcode, scode, ec)
  JOIN game_machines m ON m.code = v.mcode
 WHERE s.machine_id = m.id AND s.code = v.scode;
UPDATE game_machines SET note = note || ' ⚙️ Recognised in the game since 11/28 (labels only — the jobs still move him).'
 WHERE code IN ('decisions-hold_block', 'lose-team', 'lose-ways', 'win-ways');
COMMIT;
