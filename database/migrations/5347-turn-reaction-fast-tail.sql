-- 5347 (2026-12-04): 🧠 Brain slice 2, the fast tail (game-brains.md §10c; game/CONCEPTS.md "The player's brain" slice 2).
-- Real men's turn for home after a loss has a fast tail (DFL: 17 / 9 / 5 / 2 % within 1 s by 0-10 / 10-20 / 20-35 / 35+ m
-- off the ball) that one reaction for every man cannot make. benchmarks_tracking_turnreact_players.py asks whether that
-- tail is the MAN or the MOMENT: 150 man-matches with 20+ reactions, spread of men's within-1-s shares 5.1 points v 4.1
-- with the labels shuffled (ratio 1.24, about a third of the variance is the man), split-half r 0.26 (share) / 0.37
-- (median). Mostly the moment, partly the man. So his reaction for one turn = see_react × (1 + spread·u + man·v): u drawn
-- per turn, v once per man for the match (deterministic, detNoise). Dials physics.phase.see_react_spread / _man; no row =
-- the one reaction as before (goldens unchanged, ctest 31/31).
--
-- Fitted 12/04 on the club DB, seed 2000: 5 settings x 2 x 90, then 4 x 90 base v chosen. TURN REACTION by m off the ball
-- 0-10 / 10-20 / 20-35 / 35+ (real DFL; base = mig 5346 alone; this = spread 1.2, man 0.8 (≈ the DFL third), reaction 0.8 s):
--   median s        real 1.8 / 2.0 / 2.2 / 2.4   base 2.2 / 2.4 / 2.2 / 2.4   this 2.0 / 2.2 / 2.2 / 2.4
--   within 1 s %    real  20 /  13 /   9 /   8   base   9 /   4 /   1 /   1   this  15 /   6 /   4 /   2
--   within 2 s %    real  47 /  35 /  26 /  20   base  44 /  32 /  28 /  19   this  52 /  38 /  31 /  25
--   not in 5 s %    real  24 /  32 /  43 /  54   base  11 /  18 /  31 /  49   this  10 /  16 /  27 /  40  (moved away: slice 3)
-- FOUND: the tail stops at ~15 / 5 / 3 / 2 % whatever the spread (1.6 / 1.1 gave the same). Beyond 10 m off the ball even an
-- instant read does not get him to 2 m/s home in 1 s: that is his pace once he has read it (the shape's easing toward his
-- spot), not his perception — the next lever, not this one.
-- Scorecard, 4 x 90 base -> this (StatsBomb PL 15/16): shots 11.6 -> 13.3 a team-match (13.0), blocked 14.0 -> 17.9 % (29.1),
-- shot distance mix <12 / 12-18 / 18-25 m 25 / 35 / 27 -> 31 / 29 / 31 % (31 / 26 / 30), tackles 16.5 -> 19.3 (20.3), crosses
-- 5.3 -> 6.4 (11.5), corners 2.3 -> 3.1 (5.4); further: goals 2.62 -> 3.00 a team-match (1.35; 4 matches ~ +-1 goal of noise),
-- aerial duels 45.8 -> 40.8 a match (44.3), switches 9.5 -> 8.4 (10.7). PHASE AGREEMENT: all ten agree 91.9 -> 91.6 %, splits
-- 2.2 -> 1.8 s median.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, is_read, in_sim) VALUES
 ('read_possession_reaction_spread', 'game/src/ai/Brain.cpp', 1, 'Brain::think', 'Brain', 'brain slice 2 12/04', 'individual',
  'His reaction to a turnover he has noticed is his own for that moment: see_react × (1 + spread·u + man·v), u drawn per turn, v per man (physics.phase.see_react_spread / see_react_man) — real men''s fast tail is mostly the moment, partly the man (DFL).',
  'unnamed', NULL, true, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;

INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'phase', 'see_react_spread', 1.2, 'share', 'fast tail: his reaction for one turn ± this share, drawn per turn; fitted to DFL turn reaction 12/04, mig 5347'),
 ('physics', 'phase', 'see_react_man',    0.8, 'share', 'fast tail: ± this share, drawn once per man (DFL: about a third of the spread is the man); 12/04, mig 5347'),
 ('physics', 'phase', 'see_react_s',      0.8, 's',     'from noticing to his read turning, the centre of his draw (was 1.0, mig 5346); refitted 12/04, mig 5347')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, unit = EXCLUDED.unit, note = EXCLUDED.note;
