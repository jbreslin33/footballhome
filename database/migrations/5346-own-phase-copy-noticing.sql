-- 5346: 🧠 Each man's own copy of whose ball it is — switched on (game/CONCEPTS.md "The player's brain" slice 2 · game-brains.md
-- §10c slice 2; owner 12/03 "continue"). The machinery is G5.265 / mig 5051 (Pass 2, 11/28), parked with its dials off: his
-- read of a turnover turns only once he NOTICES it — the ball inside his field of view, within feel_m of it, or a mate within
-- call_m who has read it calls "Away!" / "Ours!" — then his reaction; and his pace back into shape follows HIS read, not the
-- truth (physics.shape.by_read). The 11/28 trial left noticing near-instant (turn reaction unchanged).
--
-- Fitted 12/03 to the DFL TURN REACTION (benchmarks_tracking_turnreact.py: after a loss, the loser's outfielders not already
-- going home — first 2 m/s+ toward their own goal line; Bassek et al. 2025, 7 Bundesliga matches) over 8 settings, 2 x 90 each,
-- then 4 x 90 (seed 2000) base v chosen. Median s by m off the ball 0-10 / 10-20 / 20-35 / 35+ (turned within 2 s):
--   real DFL        1.8 / 2.0 / 2.2 / 2.4   (47 / 35 / 26 / 20 %)
--   dials off       1.4 / 1.6 / 1.6 / 1.6   (72 / 62 / 53 / 45 %)
--   this            2.0 / 2.2 / 2.2 / 2.4   (49 / 33 / 31 / 20 %)
-- Same 4 x 90, base -> this (StatsBomb PL 15/16): counter-press 36.2 -> 32.8 % (21.0), goals a team-match 2.38 -> 1.50,
-- possessions won 35 m+ out 85.4 -> 81.9 (40.5), passes 451.5 -> 452.2 (433.8), completion 78.7 -> 79.5 % (77.5), pressures
-- 328 -> 342 (151.8, the one that moved the wrong way). PHASE AGREEMENT (new harness line): all ten agree 92 % of the time,
-- a split in 90 % of team-minutes, splits 2.2 s median.
-- Not reached, and not this lever: real men's fast tail (8-20 % turn within 1 s — one reaction for every man cannot make it;
-- per-player perception profiles will) and the 24-54 % who do not run home in 5 s at all (a decision, not noticing: slice 3).
-- No row = as before (engine tests unchanged). The live game plays it once fh-game restarts.
INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'phase', 'see_turnover', 1,   'on',  'his read of a turnover turns once he notices it (G5.265; on 12/03, mig 5346)'),
 ('physics', 'shape', 'by_read',      1,   'on',  'his pace into shape follows his own read of whose ball it is (on 12/03, mig 5346)'),
 ('physics', 'phase', 'fov_cos',      0.5, 'cos', 'noticing: the ball within ~60 deg of where he faces (~120 deg of attention); fitted to DFL turn reaction 12/03, mig 5346'),
 ('physics', 'phase', 'feel_m',       6,   'm',   'noticing: within this of the ball he knows without looking; fitted 12/03, mig 5346'),
 ('physics', 'phase', 'see_react_s',  1.0, 's',   'from noticing to his read turning; fitted to DFL turn reaction 12/03, mig 5346')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, unit = EXCLUDED.unit, note = EXCLUDED.note;

-- The game page's HUD says it (What he reads → possession): his read, and when the ball has turned but he has not noticed.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', 'Game HUD — possession read: the ball turned, he has not noticed', 'taxonomy', 'hud_poss_turning',
       '(it has turned — he hasn''t noticed yet)', 943, true, false
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'taxonomy' AND m.tier = 'hud_poss_turning');
