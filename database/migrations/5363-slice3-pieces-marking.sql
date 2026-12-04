-- 5363 (2026-12-04): 🧩 Slice 3 starts — pieces decide (docs/game-brains.md §10b / §10c; owner 12/04 "yes, start slice 3 with
-- marking"). A piece is one football idea written once as a class (game/src/ai/Pieces.hpp): it recognises its situation from
-- what its player perceives and names the state that executes it. Every man holds an ordered array of pointers to his pieces;
-- out of possession his brain walks HIS array, first that applies wins, none → his instinct (his block spot). Today's engine is
-- everyone's starting array (Press, DoubleTeam, Marking), so nothing changes: goldens byte-identical, ctest green. Marking is
-- the first piece wrapped as its own class; a man who does not hold it holds his block spot instead.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('piece_walk', 'game/src/ai/Pieces.cpp', 1, 'PieceBook::pick', 'PieceBook', 'slice 3 12/04', 'individual',
  'His brain loop out of possession: walk the pieces HE holds in his order, the first whose situation he perceives wins; none → his instinct (hold his block spot).',
  'concept', NULL, true, true),
 ('piece_marking', 'game/src/ai/Pieces.cpp', 1, 'MarkingPiece::applies', 'MarkingPiece', 'slice 3 12/04', 'individual',
  'The Marking piece: he reads they have the ball and he has a man to mark (the block''s zone assignment, G5.72) → mark his man (MarkMan). A man without it holds his block spot.',
  'concept', 189, true, true),
 ('piece_double_team', 'game/src/ai/Pieces.cpp', 1, 'DoubleTeamPiece::applies', 'DoubleTeamPiece', 'slice 3 12/04', 'individual',
  'The DoubleTeam piece (the old Pick branch behind the piece interface): he is his side''s second man onto the carrier → double-team the ball.',
  'concept', 12, true, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;
