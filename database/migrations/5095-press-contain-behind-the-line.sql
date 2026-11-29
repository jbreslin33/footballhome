-- 5095: behind the plan's line of engagement the presser CONTAINS rather than nobody going (evaluation 11/28: their man
-- on the ball in his own half was pressured 66 times a team-match with plans on v 85 off v 91 real DFL — a real mid
-- block still closes the man down, it just doesn't commit). Owner: "continue" on the recommended fix (a).
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('press_plan_contain', 'game/src/ai/DefendingBlock.cpp', 144, 'PressBall::act', 'PressBall', 'mig 5095', 'individual',
  'Behind his plan''s line of engagement the presser contains: he closes the man on the ball down at the fitted stand-off but never dives in — the tackle waits until the ball crosses the line.',
  'concept', 157, 'engage-or-contain', 'medium', false, true)
ON CONFLICT (code) DO NOTHING;
UPDATE game_engine_behaviours SET line = 472, what = 'The plan''s line of engagement: while their man on the ball is nearer his own goal than it, the presser contains instead of engaging (generic plans: halfway; Klopp: their box; a low block: our third).' WHERE code = 'press_plan_line_of_engagement';
UPDATE game_engine_behaviours SET line = 476 WHERE code = 'press_plan_trigger';
UPDATE game_engine_behaviours SET line = 120 WHERE code = 'press_plan_angle';
UPDATE game_engine_behaviours SET line = 636 WHERE code = 'block_plan_defensive_line';
COMMIT;
