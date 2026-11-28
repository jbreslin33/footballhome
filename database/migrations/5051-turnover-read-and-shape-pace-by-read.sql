-- 5051 (2026-11-28): Pass 2 starts (owner: "yes" to adopting the turnover read with Shape). Registers the adopted
-- G5.265 turnover read (physics.phase.see_turnover — a man's read turns once he NOTICES: sees it, is near it, or
-- hears a mate's call) and Shape's first drive (physics.shape.by_read — his shape pace follows his own read, not
-- the truth). Both dials off (no row) = the sim as it was; goldens unchanged, ctest 31/31.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('read_possession_see_turnover', 'game/src/ai/Brain.cpp', 1, 'Brain::think', 'Brain', 'pass 2 11/28', 'individual', 'His possession read turns only once he notices the turnover — the ball in front of him (field of view), within feel_m of it, or a mate''s call — then his reaction; never noticed, unnoticed_max after (physics.phase.see_turnover).', 'unnamed', NULL, true, true),
 ('read_possession_hear_call', 'game/src/ai/Brain.cpp', 1, 'Brain::think', 'Brain', 'pass 2 11/28', 'individual', '"Away!" / "Ours!": a mate within call_m who has already read the new side for call_delay tells him.', 'unnamed', NULL, true, true),
 ('shape_pace_by_read', 'game/src/ai/Brain.cpp', 1, 'Brain::brakeToArrive', 'Brain', 'pass 2 11/28', 'individual', 'Shape drives: his pace back into the shape follows HIS read of whose ball it is, not the truth — a man who has not noticed the turnover keeps his old urgency (physics.shape.by_read).', 'unnamed', NULL, true, true);
UPDATE game_machines SET note = note || ' Pass 2 (11/28): his pace into the shape follows this machine''s state (his own read) with physics.shape.by_read on.'
 WHERE code = 'decisions-hold_block';
COMMIT;
