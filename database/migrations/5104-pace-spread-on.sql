-- 5104: the pace rating's spread is ON (fitted mig 5096, held at 0 until checked). Harness 11/28, 8 matches each,
-- plans on: top speed per man-match p10 / p50 / p90 — ratings off 8.62 / 8.85 / 9.02 (spread 0.40, everyone alike),
-- ratings on 8.24 / 8.85 / 9.62 (spread 1.38) v real DFL 7.71 / 8.35 / 9.08 (spread 1.37). The spread matches and the
-- median doesn't move. Open, separate: the whole engine runs ~0.5 m/s above the real median (its one top speed,
-- 9.2, predates this measure) — a calibration of its own.
UPDATE game_rating_effects SET per_point = 0.0755,
       note = 'top speed, m/s a point off the league mean (fitted 11/28: DFL p10/p90 7.71/9.08 m/s over ratings 58/78, ×9.2/8.35; checked: harness spread 1.38 v real 1.37)'
 WHERE attribute = 'pace' AND field = 'max_speed_mps';
