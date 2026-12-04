-- 5350 (2026-12-04): 🧠 Brain slice 3, the first decision — who stays up when we lose it (game-brains.md §10c; game/CONCEPTS.md
-- "The player's brain"). benchmarks_tracking_turnreact_roles.py (DFL, 7 matches): caught AHEAD of the ball after a loss, real
-- strikers do not run home in 5 s 43 % of the time, attacking mids 32, wide men 20, CB / FB / DM 14-15. Ours 1-9 % for all:
-- the block spot tables are where real men settle, so every forward ran straight back to his.
-- The moment HIS read turns to theirs (slice 2's own copy), a man ahead of the ball holding shape draws once whether he stays
-- up as the outlet (physics.recover.stay_up_<role>); staying, he holds the spot he stood on for stay_up_s, until his read
-- turns back or the ball is level with him. No row = 0 = off (engine tests unchanged).
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('recover_stay_up_decide', 'game/src/ai/Brain.cpp', 1, 'Brain::stayUpDecide', 'Brain', 'brain slice 3 12/04', 'individual',
  'When his own read turns to theirs and he is ahead of the ball, holding shape: one draw by his role whether he stays up as the outlet (physics.recover.stay_up_<role>; DFL: ST 43 %, AM 32, wide 20, CB/FB/DM 14-15 do not run home in 5 s).',
  'unnamed', NULL, false, true),
 ('recover_stay_up_outlet', 'game/src/ai/DefendingBlock.cpp', 1, 'HoldBlockSpot::act', 'HoldBlockSpot', 'brain slice 3 12/04', 'individual',
  'Staying up: he holds the spot he stood on when we lost it, not the block spot, for stay_up_s or until his read turns back or the ball is level with him.',
  'unnamed', NULL, false, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;

-- Fitted 12/04 (club DB, seed 2000): 3 settings x 2 x 90, then 4 x 90 base v chosen. Not in 5 s / within 1 s, AHEAD of the ball
-- (real DFL): ST 12 / 7 -> 39 / 6 (43 / 6), AM 14 / 6 -> 25 / 7 (32 / 15), wide 8 / 7 -> 16 / 6 (20 / 14); CB / FB / DM unchanged
-- (no draw). TURN REACTION not in 5 s by m off the ball 0-10 / 10-20 / 20-35 / 35+: 10 / 16 / 27 / 40 -> 17 / 23 / 32 / 40 (24 / 32
-- / 43 / 54). Scorecard 4 x 90 (StatsBomb PL 15/16), mostly inside a 4-match noise: goals 3.00 -> 3.12 a team-match (1.35),
-- passes 447 -> 448 (434), shots 13.3 -> 14.5 (13.0), crosses 6.4 -> 7.6 (11.5), cut-backs 1.8 -> 2.9 (3.9), take-on success
-- 53 -> 61 % (59), corners 3.1 -> 2.0 (5.4), tackles 19.3 -> 17.1 (20.3).
-- Still owed: goal-side men run home too often (not in 5 s 24-36 % v 38-59 %), the AM's fast turn (7 v 15 %).
INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'recover', 'stay_up_st',   0.55, 'share', 'caught ahead of the ball when his read turns: a striker stays up as the outlet this often (DFL: 43 % do not run home in 5 s); 12/04 mig 5350'),
 ('physics', 'recover', 'stay_up_am',   0.40, 'share', 'the same for an attacking mid (DFL 32 %); 12/04 mig 5350'),
 ('physics', 'recover', 'stay_up_wide', 0.20, 'share', 'the same for a wide man (DFL 20 %); 12/04 mig 5350'),
 ('physics', 'recover', 'stay_up_s',    5,    's',     'how long he holds his ground before the block has him again (or sooner: his read turns back, the ball level with him); 12/04 mig 5350')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, unit = EXCLUDED.unit, note = EXCLUDED.note;
