-- 5114: behind the line of engagement a containing presser tackles at 0.6 of his usual rate. Harness sweep 11/28 (8 matches
-- each, plans on): 0 → ball in play 59.1 % / fouls 7.0 / free kicks 5.5; 0.6 → 55.6 % / 11.2 / 9.3; 1.0 → 54.6 % / 12.8 /
-- 11.0 — real 55.2 % / 12.5 / 10.5. 0.6 = the dead time real, fouls near, and containing still means something.
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'plan', 'contain_tackle', 0.6, 'x', 'a containing presser''s tackle rate (fitted 11/28, mig 5114)')
ON CONFLICT DO NOTHING;
