-- 5113: the engine keeps men onside (card #184), and containing still tackles when it's on (mig 5111's dial).
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, confidence, is_read, in_sim) VALUES
 ('stay_onside', 'game/src/ai/Brain.cpp', 1111, 'Brain::stayOnside', 'Brain', 'mig 5113', 'individual',
  'Our ball, live: a man not on it, holding his shape or attacking the box, keeps his spot just behind their offside line (physics.shape.onside_m); past it he comes back toward our goal — the only way onside. Runs onto the line keep their own timing.',
  'concept', 184, 'medium', false, true)
ON CONFLICT (code) DO NOTHING;
UPDATE game_engine_behaviours SET line = 144,
       what = 'Behind his plan''s line of engagement the presser contains: closes the man on the ball down at the fitted stand-off and dives in only at physics.plan.contain_tackle of his usual rate.'
 WHERE code = 'press_plan_contain';
COMMIT;
