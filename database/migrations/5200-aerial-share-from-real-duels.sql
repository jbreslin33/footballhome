-- 5200: every man's aerial duel share from his real record (11/30). Found: nothing set a body's aerial share, so every man was 50
-- and every aerial duel a coin flip (World::aerialWinner: 50 + (his - theirs) x duel_slope 0.6). Now (GameServer::applyAerials)
-- share = 50 + share_per_pct x (his aerial duels won % - 50), his StatsBomb PL 2015/16 record (mig 5190) shrunk 20 duels toward
-- 50, clamped 5-95. Fit on the slope of each man's engine win % on his real one (16 matches an arm, 40 men with 10+ duels):
-- k 0 -> slope -0.13 (r -0.22) · 1.1 -> 0.77 (r 0.72) · 1.67 -> 1.51 (r 0.89): 1.3 interpolated for slope 1 (above 1 because a
-- strong header often meets a weak one). Real 55 %+ men won 49 % of their engine duels with k 0, 61 % at 1.1, 74 % at 1.67.
-- League: aerial duels 52.5 / 50.5 / 54.4 a match (real 44.1), goals 2.28 / 2.75 / 2.56 (real ~2.7; within the noise of 16).
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'aerial', 'share_per_pct', 1.3, 'x', 'his aerial duel share = 50 + this x (his real aerial duels won % - 50) (fitted 11/30, mig 5200)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
