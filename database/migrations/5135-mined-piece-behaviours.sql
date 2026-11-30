-- 5135: the engine behaviours that play a club's mined pieces (DefendingBlock::dataPieces; mig 5132's game_team_engine_pieces).
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('piece_data_go', 'game/src/ai/DefendingBlock.cpp', 540, 'DefendingBlock::dataPieces', 'DefendingBlock', 'mig 5132', 'team',
  'A club''s mined piece fires: their man of a role receives in a zone / lane / moment where the 2015/16 manager''s side sent one position more than the league did — our nearest man of that position (within 25 m) goes to him, as often as the team did it above the league.',
  'concept', 190, 'close-down', 'medium', false, true),
 ('piece_data_hold', 'game/src/ai/DefendingBlock.cpp', 541, 'DefendingBlock::dataPieces', 'DefendingBlock', 'mig 5132', 'team',
  'A club''s mined "nobody goes" piece fires: in that situation the 2015/16 manager''s side let the man have it more than the league did — nobody presses him for 3 s.',
  'concept', 67, 'compact-block', 'medium', false, true)
ON CONFLICT (code) DO NOTHING;
