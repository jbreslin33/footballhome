-- 5219: 🧤 Only a strike at goal is a shot for the keeper (physics.keeper.shots_only = 1). Before, any fast ball of theirs (12 m/s+)
-- was "their shot": his reach shrank to the shot reach and he braced for a strike (reaction hold, dive) — so a lofted pass or a
-- cross dropping into his box was played like a shot. Now a strike = a shot (penalties and free kicks too) or a header at goal
-- (World::strike_at_goal_); any other ball he reads and takes at his full reach. Sim v real (docs/goals-conceded-vs-principles.md):
-- 40 matches an arm, goals 5.30 -> 5.17 a match, goals off a pass with no shot 20 -> 16 — the smaller part of that bug; the rest
-- is his catch height (a ball 2.6-2.9 m over him is out of his 2.2 m) and his brain leaving the chase 0.2 s before it drops.
-- Engine tests unchanged with the switch off. The live game plays it once the fh-game image is rebuilt from this commit.
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'keeper', 'shots_only', 1, 'switch', 'only a strike at goal (shot / header at goal) shrinks the keeper''s reach and makes him brace (12/01, mig 5219)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
