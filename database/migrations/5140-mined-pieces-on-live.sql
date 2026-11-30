-- 5140: the mined pieces ON again in the live game (physics.plan.mined = 1), now TWO-SIDED (migs 5138/5139: also what a
-- 2015/16 side did LESS than the league, judged on the engine's position groups, fitted against the engine's own rates).
-- Harness 11/30, Spurs v West Brom, 16 matches an arm: goals 2.28 → 2.25, shots 13.1 → 11.8, take-on success 51.5 → 56.8
-- (real 58.7), no blow-up (one-sided, mig 5137: goals 2.7–3.2). The sides still don't separate in their third (44 v 44;
-- real 34 v 29) — that is a team trait (engagement height / intensity), the next step. Owner 11/30: "turn them on if it holds up".
-- Set the value back to 0 to switch them off.
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'plan', 'mined', 1, 'switch', 'mined manager pieces on in the live game, two-sided (mig 5140; off was mig 5137)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
