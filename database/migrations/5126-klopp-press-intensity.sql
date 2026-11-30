-- 5126: Klopp's press INTENSITY, fitted to the real Liverpool 2015/16 change (game/scripts/benchmarks_lfc_coach_change.py:
-- Rodgers → Klopp, same squad: pressures +17 % a match, the share in their third unchanged at 19 %, possession 52 → 58).
-- His plan alone (line of engagement at their box, back line +8.4 m) gave +6.7 % and pushed the press higher only
-- (share 11.9 → 16.4 %). Harness 11/29, Liverpool v Arsenal, 6 matches an arm, only Liverpool's plan switched:
--   + presser closer (stand-off × 0.75) and his own trap share 40 % → pressures +17.2 %, share 14.9 %, possession 53.6.
-- Two team-wide plan vars (no row = 1 and the league trap dial): the engine reads them through GameServer::applyPlans.
-- A first fit on one opponent: to be confirmed across opponents.
INSERT INTO game_class_vars (class_id, position, var, value, note, against, source)
SELECT c.id, '', v.var, v.val::jsonb, v.note, '', 'derived'
  FROM game_classes c, (VALUES
   ('press_stand_off_x', '0.75', 'the presser closes 25 % nearer than the league''s fitted stand-off (fitted 11/29 to Liverpool 15/16 Rodgers → Klopp, mig 5126)'),
   ('trap_share', '0.4', 'his side traps (double-teams) the carrier on 40 % of touchline spells (fitted 11/29, mig 5126)')
  ) v(var, val, note)
 WHERE c.code = 'klopp433'
ON CONFLICT (class_id, position, var, against) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;

-- the engine behaviour the two vars drive
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('press_plan_intensity', 'game/src/ai/DefendingBlock.cpp', 105, 'PressBall::act', 'PressBall', 'mig 5126', 'team',
  'A plan''s press intensity: the presser closes nearer than the league stand-off (press_stand_off_x) and the side traps the carrier on its own share of touchline spells (trap_share) — Klopp''s Liverpool pressed ~17 % more everywhere, not only higher.',
  'concept', 68, 'press-as-unit', 'medium', false, true)
ON CONFLICT (code) DO NOTHING;
