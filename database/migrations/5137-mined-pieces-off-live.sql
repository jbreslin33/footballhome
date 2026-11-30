-- 5137: the mined pieces OFF in the live game for now (physics.plan.mined = 0). Harness 11/29, Spurs v West Brom, 8 matches
-- an arm: with them on, goals 2.4 → 2.7–3.2 a team and West Brom pressed HIGHER (in their third 42 → 45–49; real WBA 29).
-- Cause: the pieces are one-sided — only what a club did MORE than the league — so a deep side's few above-league quirks
-- push it the wrong way. Next: two-sided pieces (also what a club did LESS than the league). The data, the pages, the
-- calibration (mig 5136) and the usage report stay; delete this row to play them again.
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'plan', 'mined', 0, 'switch', 'mined manager pieces off in the live game until they are two-sided (mig 5137)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
