-- 5115: stay onside ON in the live game (card #184). Harness 11/28, 8 matches each, plans on: passes 412 → 439 (real 434),
-- shots 12.5 both, box arrivals 20.3 → 20.6 (22.1), offside FKs 0.8 both (~1.1), ball in play 55.6 → 57.6 % (55.2 — watch).
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'shape', 'onside_m', 0.6, 'm', 'our ball: a man''s spot kept this far behind their offside line (mig 5115)')
ON CONFLICT DO NOTHING;
