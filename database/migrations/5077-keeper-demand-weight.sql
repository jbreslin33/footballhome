-- 5077 (2026-11-28): tidy — the keeper role is mostly goalkeeping: weight 12 (was 3), so an outfielder in goal derives ~13, not 24.
-- (The class-vars trigger recomputes every player's role and card numbers.)
UPDATE game_class_vars SET value = '12' WHERE var = 'demand:goalkeeping' AND class_id = (SELECT id FROM game_classes WHERE code = 'r_gk');
