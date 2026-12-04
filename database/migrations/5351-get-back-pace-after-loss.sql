-- 5351 (2026-12-04): 🧠 Brain slice 3 — the men goal-side of the ball ran home too fast (game-brains.md §10c; game/CONCEPTS.md
-- "The player's brain"). After a loss, goal-side of the ball, real men end 5 s on about where they were (median m home: CB
-- -0.3, FB +0.7, DM -0.8; a quarter step UP 5 m+) and peak at a jog (median 1.6-2.0 m/s); ours covered the same ground in a
-- burst (CB / FB / DM / ST peaks 2.1 / 3.1 / 2.6 / 2.8 m/s v 1.6 / 2.0 / 1.7 / 1.3) — GAME_TURN_DIAG + the goal-side cut of
-- benchmarks_tracking_turnreact_roles.py. Two dials:
--   physics.body.shape_tau_back_s 2.5 -> 5: a spot goal-side of him closed in 5 s, not 2.5 (G5.32's fit predates the read).
--   physics.body.shape_tau_danger_s 2 (new, def_danger_get_back_eased): inside the danger zone he eases too, on 2 s — before,
--     every holder there ran at the defending pace however small his gap. No row = 0 = as before (engine tests unchanged).
-- Fitted 12/04 (club DB, seed 2000): 4 settings x 2 x 90, then 4 x 90 v the live game (mig 5350). DFL in brackets:
--   5+ m/s back further out, by s since lost 0-2 / 2-4 / 4-6 / 6-10 / 10+: 1.2 / 7.1 / 11.1 / 5.8 / 2.3 -> 0.9 / 5.0 / 7.0 / 3.5 / 1.7
--     (1.3 / 4.1 / 5.6 / 4.9 / 1.6); inside 40 m: 4.1 / 14.7 / 26.8 / 22.9 / 11.8 -> 4.3 / 13.6 / 24.3 / 20.7 / 9.7 (3.6 / 8.4 / 12.3
--     / 12.9 / 10.0) — still twice real 2-10 s, now half of it marking men (mark his man 24 -> 32 % of 5+ m/s steps): owed.
--   TURN REACTION not in 5 s by m off the ball: 17 / 23 / 32 / 40 -> 20 / 29 / 37 / 45 (24 / 32 / 43 / 54); goal-side by role:
--     CB 36 -> 43 (45), FB 24 -> 29 (38), DM 31 -> 32 (44), AM 42 -> 46 (50), wide 34 -> 39 (42), ST 36 -> 41 (59).
--   Scorecard 4 x 90 (StatsBomb PL 15/16): goals 3.12 -> 2.12 a team-match (1.35), passes 448 -> 428 (434), fouls 9.9 -> 12.0
--     (12.5), free kicks 10.1 -> 13.5 (12.6), corners 2.0 -> 2.4 (5.4); further: shots 14.5 -> 11.0 (13.0), crosses 7.6 -> 6.4
--     (11.5), cut-backs 2.9 -> 1.5 (3.9), offsides 1.8 -> 3.0 (2.0). Within 2 s at 10-20 m 35 -> 29 % (35).
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('def_danger_get_back_eased', 'game/src/ai/Brain.cpp', 1, 'Brain::brakeToArrive', 'Brain', 'brain slice 3 12/04', 'individual',
  'Inside the danger zone a holder still closes the gap to his spot on a tau of its own (physics.body.shape_tau_danger_s), not flat out whatever the gap — DFL: 5+ m/s back inside 40 m 12 % of steps 4-6 s after the loss, ours 27 % at a sprint.',
  'unnamed', NULL, false, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;
INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'body', 'shape_tau_back_s',   5, 's', 'a spot goal-side of him closed in this (was 2.5, G5.32); refitted 12/04 to the DFL goal-side pace after a loss, mig 5351'),
 ('physics', 'body', 'shape_tau_danger_s', 2, 's', 'inside the danger zone he closes his gap on this too, not flat out (12/04, mig 5351)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, unit = EXCLUDED.unit, note = EXCLUDED.note;
