-- 5092: the engine's two plan-method behaviours (mig 5090) in the catalogue; line numbers of the mig 5088 ones refreshed.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('press_plan_trigger', 'game/src/ai/DefendingBlock.cpp', 472, 'DefendingBlock::assign', 'DefendingBlock', 'mig 5090', 'individual',
  'The plan''s press trigger: their man with that number receives and the one of ours whose pressTrigger names him presses — the nearest such, behind the line of engagement too (Klopp''s wingers on their centre-backs).',
  'concept', 131, 'press-trigger', 'medium', false, true),
 ('press_plan_angle', 'game/src/ai/DefendingBlock.cpp', 120, 'PressBall::act', 'PressBall', 'mig 5090', 'individual',
  'The plan''s angle: the presser arrives along the pass to the man his method names (their number, the nearest to the carrier) — that man in his cover shadow.',
  'concept', 27, 'cover-shadow', 'medium', false, true)
ON CONFLICT (code) DO NOTHING;
UPDATE game_engine_behaviours SET line = 468 WHERE code = 'press_plan_line_of_engagement';
UPDATE game_engine_behaviours SET line = 628 WHERE code = 'block_plan_defensive_line';
UPDATE game_engine_behaviours SET line = 35 WHERE code = 'do_plan_matchup';
DELETE FROM message_templates WHERE kind = 'taxonomy' AND tier = 'cls_tactics_note';   -- the plan's own note says it
COMMIT;
