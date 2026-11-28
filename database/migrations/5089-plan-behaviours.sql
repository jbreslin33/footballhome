-- 5089: the engine's three plan behaviours (mig 5088) in the catalogue (check_engine_sync: the list and the table agree).
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('press_plan_line_of_engagement', 'game/src/ai/DefendingBlock.cpp', 440, 'DefendingBlock::assign', 'DefendingBlock', 'mig 5088', 'team',
  'The plan''s line of engagement: while their man on the ball is nearer his own goal than it, nobody presses — the block holds and lets him have it (generic plans: halfway; Klopp: their box; a low block: our third).',
  'concept', 116, 'block-height', 'medium', false, true),
 ('block_plan_defensive_line', 'game/src/ai/DefendingBlock.cpp', 580, 'DefendingBlock::spot', 'DefendingBlock', 'mig 5088', 'team',
  'The plan''s defensive line: the whole block sits that many metres higher (Klopp +8.4) or deeper (a low block −6.3) than its formation''s generic plan.',
  'concept', 114, 'engage-line', 'medium', false, true),
 ('do_plan_matchup', 'game/src/ai/concepts/DirectOpponent.cpp', 35, 'DirectOpponents::configure', 'DirectOpponents', 'mig 5088', 'individual',
  'A coach''s directOpponent in his plan beats the shared numbers for that man (Klopp''s false 9 takes their 6, not their 4 or 5); a computed one leaves the numbers to decide.',
  'concept', 36, 'match-up', 'high', true, true)
ON CONFLICT (code) DO NOTHING;
-- the HUD's plan lines (mig 5088) are read with the taxonomy copy the HUD already loads
UPDATE message_templates SET kind = 'taxonomy' WHERE kind = 'game_hud' AND tier IN ('hud_plan', 'hud_plan_detail');
COMMIT;
-- the team-sheet picker on the Classes tab (a named man's box)
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: team sheet', 'taxonomy', 'cls_sheet', 'Team sheet — he plays:', 914, true, false),
 ('Football', 'Taxonomy — classes: team sheet auto', 'taxonomy', 'cls_sheet_auto', 'Auto — his best role ({v})', 915, true, false);
