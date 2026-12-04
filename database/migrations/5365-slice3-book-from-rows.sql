-- 5365 (2026-12-04): 🧩 Slice 3 — each man's book of pieces from the rows (docs/game-brains.md §10b/§10c). The pieces he does
-- not hold already reach the engine (mig 5125: game_team_missing_pieces — a game_player_pieces row with mastery 0, or a
-- belief that neglects the concept — as pieces.t<team>.slot<k>.missing_<concept>); until now only close-down (190) was
-- honoured, by the block. Now every engine piece whose concept he lacks leaves HIS book: Marking (zonal-marking 189),
-- DoubleTeam (double-team 12); Press (close-down 190) stays the block's rule (nobody is sent). No rows = today's engine.
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('piece_book_from_rows', 'game/src/ai/Brain.cpp', 1, 'Brain::setModelParams', 'Brain', 'slice 3 12/04', 'individual',
  'Each man''s book of pieces from the rows: an engine piece whose concept he does not hold (game_player_pieces mastery 0, or a belief that neglects it) leaves his book; no rows = today''s engine.',
  'concept', NULL, false, true)
ON CONFLICT (code) DO NOTHING;
