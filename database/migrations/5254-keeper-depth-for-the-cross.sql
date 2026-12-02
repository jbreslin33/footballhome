-- 5254: the keeper's depth when a cross can come (engine switch physics.keeper.cross_depth_m, default off) gets its taxonomy
-- row (scripts/check_behaviours.sh: tag + behaviours.list line + this row). Real keepers stand 2.2 m off the line at the
-- kick (DFL, benchmarks_tracking_keeper_cross.py); ours 3.0 m.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('keeper_depth_for_the_cross', 'game/src/ai/Possession.cpp', 1046, 'Keeper::act', 'Keeper', 'mig 5254', 'keeper',
  'Their man on the ball wide inside 35 m of our line, a cross can come: the keeper stands cross_depth_m off his line (real keepers 2.2 m at the kick, DFL) (physics.keeper.cross_depth_m, off).',
  'concept', 232, 'command-box', 'high', false, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;
