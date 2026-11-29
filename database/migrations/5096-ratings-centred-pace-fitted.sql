-- 5096: ratings centre on the LEAGUE AVERAGE, and the first fitted spread (pace).
-- The catalogue's numbers are relative (league means: pace 66.8, passing 62.8, shooting 52.4, anticipation 57.1 …),
-- not "70 = average": so each effect is per point off its attribute's league mean — the average man of the starting
-- XIs (keepers alone for goalkeeping) — and turning a spread on can never move the league averages (owner 11/28: the
-- 2015/16 stats "have baked in that teams and players are diff ratings").
-- PACE: real top speeds (DFL, 160 man-matches, benchmarks_tracking_topspeed.py) p10 / p50 / p90 7.71 / 8.35 / 9.08
-- m/s; our starters' pace ratings p10 / p90 58 / 78 → 1.37 m/s over 20 points, × 9.2 / 8.35 into the engine's top
-- speed = 0.0755 m/s a point.
BEGIN;
CREATE OR REPLACE VIEW game_rating_centres AS
  SELECT r.attribute, avg(r.rating)::numeric(6,2) AS centre
    FROM game_demo_teams t, game_team_ratings(t.name) r
   WHERE (r.attribute = 'goalkeeping' AND r.ord = 0) OR (r.attribute <> 'goalkeeping' AND r.ord BETWEEN 1 AND 10)
   GROUP BY r.attribute;
-- fitted 0.0755, held at 0 until the engine that centres and caps is live and the harness TOP SPEED line checks it (mig 5097)
UPDATE game_rating_effects SET per_point = 0,
       note = 'top speed, m/s a point off the league mean (fitted 11/28: DFL p10/p90 7.71/9.08 m/s over ratings 58/78, ×9.2/8.35)'
 WHERE attribute = 'pace' AND field = 'max_speed_mps';
COMMIT;
-- a rating past the catalogue's spread can't make a superhuman: each effect is capped (delta_min … delta_max, in the
-- field's units). Pace ±1.5 m/s: Vardy's 95 would be +2.1 (11.3 m/s ≈ 41 km/h); capped he tops the league near the
-- fastest real sprinters.
ALTER TABLE game_rating_effects ADD COLUMN delta_min numeric, ADD COLUMN delta_max numeric;
UPDATE game_rating_effects SET delta_min = -1.5, delta_max = 1.5 WHERE attribute = 'pace' AND field = 'max_speed_mps';
