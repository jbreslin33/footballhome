-- (2026-12-04): 🧩 Slice 3 — HIS copy of his marking job (game/CONCEPTS.md "The player's brain" slice 3). physics.mark.own
-- = 1: each man picks his own man alone from what he sees (an attacker a mate stands physics.mark.own_margin_m nearer to
-- looks taken; of the rest his nearest, his own man kept) instead of the team's greedy assignment. NO param row: off.
-- Measured 4×90 seed 2000, club DB, new MARK OVERLAP line (real DFL benchmarks_tracking_markdup.py): box doubled 7.1 → 6.1%
-- (real 15.4), free 28.4 → 29.3 (21.5); 18-35 m unchanged. Marked share in the box 73 → 61% (the gaps appear); goals/shots
-- inside 4-match noise. So the engine's missing "two on one" in the box is NOT assignment duplicates — it is men converging
-- on a dangerous runner (cover, the second defender), which neither pick does. Dial kept, off.
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('mark_pick_own', 'game/src/ai/DefendingBlock.cpp', 1, 'DefendingBlock::assignMarks', 'DefendingBlock', 'slice 3 12/04', 'individual',
  'His copy of his job: each man picks his own man alone from what he sees — an attacker a mate stands own_margin_m nearer to looks taken; of the rest his nearest, his own man kept. Duplicates and gaps happen as on a real pitch (physics.mark.own).',
  'concept', 189, true, true)
ON CONFLICT (code) DO NOTHING;
