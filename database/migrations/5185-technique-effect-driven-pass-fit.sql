-- 5185: R3 first fitted technique effect (11/30). pass-driven-medium -> risk_ground per_point -0.03 (clamp -0.9 … +2.0): a
-- passer rated 80+ within his position plays x0.1 of the ground passes the race read says they cut out, 50 = x1, 20 = x1.9.
-- Harness, 16 matches an arm (Arsenal v Leicester, Spurs v WBA, seeds 7100/7300/7500/7700), pooled by role band: top-third v
-- bottom-third driven-medium completion gap +3.1 (off) -> +6.0 (target 2.2 x the within-position sd 3.8 = 8.3: undershoots,
-- stronger only saturates the top); league totals unchanged (completion 75.7 -> 75.5 %, goals 2.28 -> 2.28 a match).
-- pass-lofted-long -> risk_high stays 0: it changes how many long balls he tries, not how many come off (docs/ratings-every-action.md).
UPDATE game_technique_effects e SET per_point = -0.03,
       note = note || ' — fitted 11/30 (mig 5185): gap +3.1 -> +6.0 pts top v bottom third within position, target 8.3'
  FROM game_techniques t WHERE t.id = e.technique_id AND t.code = 'pass-driven-medium' AND e.effect = 'risk_ground';
