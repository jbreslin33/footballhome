-- 5188: R3 long ball (11/30) — a long-ball rating acts on the DELIVERY. Lever test (8 matches an arm): lofted kicks' error x0.25
-- -> long lofted completion 34.4 -> 38.5 %, x3 -> 34.2 % (one-sided: a worse ball already lands in a contest). Choice (risk_high)
-- changed how many he tries, not how many come off. New effect loft_err: his lofted kicks' aim + power error x scale
-- (GameServer::applyTechniqueEffects -> applyOrders -> World::setAction). Ships at 0 until fitted.
ALTER TABLE game_technique_effects DROP CONSTRAINT game_technique_effects_effect_check;
ALTER TABLE game_technique_effects ADD CONSTRAINT game_technique_effects_effect_check
  CHECK (effect IN ('risk_ground', 'risk_high', 'read_reach', 'loft_err'));
INSERT INTO game_technique_effects (technique_id, effect, per_point, delta_min, delta_max, note)
SELECT id, 'loft_err', 0, -0.75, 1.0, 'his long high ball: its aim and power error (negative per_point = a better long passer lands it closer to where he meant)'
  FROM game_techniques WHERE code = 'pass-lofted-long'
ON CONFLICT (technique_id, effect) DO NOTHING;
