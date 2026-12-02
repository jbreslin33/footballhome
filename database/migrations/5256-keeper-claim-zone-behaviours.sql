-- 5256: the keeper and the cross — five engine behaviours tagged in the source get their taxonomy rows
-- (scripts/check_behaviours.sh: tag + behaviours.list line + this row, or the build fails).
-- Two came in with 3d48c5c1 (keeper comes for their dropped ball, built and left off), two with the 12/01 cross-landing /
-- keeper's-call trials, one 12/02 (his claim zone). All are engine switches, default off.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('keeper_claims_ball_in_his_box', 'game/src/ai/Players.cpp', 84, 'Pick::execute', 'Pick', 'mig 5256', 'keeper',
  'Their ball dropping into his box, not a strike at goal, that he can take there no later than their first man: he comes for it (physics.keeper.claim, off).',
  'concept', 75, 'defend-the-cross', 'medium', false, true),
 ('keeper_sets_under_the_drop', 'game/src/ai/DefendingBlock.cpp', 221, 'ChaseBall::act', 'ChaseBall', 'mig 5256', 'keeper',
  'Chasing a ball still in the air he eases off over his own stopping run and sets under where it drops, instead of running through the point (physics.keeper.claim_set, off).',
  'concept', 75, NULL, 'medium', false, true),
 ('keeper_call', 'game/src/ai/DefendingBlock.cpp', 468, 'DefendingBlock::assign', 'DefendingBlock', 'mig 5256', 'keeper',
  'A ball in the air is the keeper''s only when he gets there clearly first, by call_lead ticks over our best outfielder; else that outfielder goes (physics.keeper.call_lead_ticks, off).',
  'concept', 75, 'defend-the-cross', 'medium', false, true),
 ('keeper_claim_zone', 'game/src/ai/DefendingBlock.cpp', 480, 'DefendingBlock::assign', 'DefendingBlock', 'mig 5256', 'keeper',
  'A ball in the air is the keeper''s only where he would take it close to his own line (air_claim_m); further out our first outfielder goes. Real keepers took 5.5% of their crosses 9 yd+ out (physics.keeper.air_claim_m, off).',
  'concept', 75, 'defend-the-cross', 'medium', false, true),
 ('poss_cross_lands_real_spread', 'game/src/ai/Possession.cpp', 685, 'OnBall::act', 'OnBall', 'mig 5256', 'individual',
  'A cross into space comes down where real ones do: a depth x near/middle/far cell drawn from the StatsBomb PL 15/16 table, a spot inside it (physics.cross.land_*, off).',
  'concept', 192, NULL, 'high', false, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;
