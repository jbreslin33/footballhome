-- 5303: ⚽ From midfield a lofted ball the read says they win is played at 0.35 of its share (physics.pass.high_risk_mid), not the
-- own third's 1 (high_risk_weight, mig 1645 — fitted on own-third long balls, "if in doubt, kick it long"; those stay real).
-- Midfield = the passer 35 m+ off both lines. With 1 everywhere, where the ground lanes were shut the mix tilted to the air.
-- 16 matches an arm (docs/goals-conceded-vs-principles.md 'Fix 3'), a team-match, base / 0.6 / 0.35 / StatsBomb PL 15/16:
-- midfield high passes tried 44.8 / 37.2 / 32.1 / 29.4, lost 25.6 / 20.3 / 16.7 / 15.1; aerial duels a match 57.4 / 52.2 / 41.7 / 44.1;
-- completion 75.5 / 77.2 / 78.3 / 77.5 %. Midfield losses overall stay high (48.5 -> 42.0 v 32.5): the ground ball takes the volume.
-- No row = as before (engine tests unchanged). The live game plays it once the fh-game image is rebuilt from this commit.
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'pass', 'high_risk_mid', 0.35, 'share', 'from midfield (35 m+ off both lines) a high pass the read says they win, at this share; 0 = high_risk_weight (12/03, mig 5303)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
