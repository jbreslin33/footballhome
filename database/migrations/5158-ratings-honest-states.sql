-- 5158: 📊 Ratings tells the truth (11/30): only pace has a fitted strength (game_rating_effects.per_point ≠ 0); passing, shooting,
-- first touch, tackling, anticipation, goalkeeping and power are plumbed in at strength 0 — they move nothing yet.
UPDATE message_templates SET body = '{n} ratings every player has today. {w} actually changes the engine; {z} are plumbed in but at strength 0 — not yet fitted to the real difference between players, so they change nothing; the rest are not in the engine. Every rating must work in the engine, and every technique gets its own rating next (R3).'
 WHERE kind = 'taxonomy' AND tier = 'rt_lead';
UPDATE message_templates SET body = '✅ changes the engine' WHERE kind = 'taxonomy' AND tier = 'rt_engine_yes';
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — rating engine zero', 'taxonomy', 'rt_engine_zero', '🟡 plumbed in, strength 0', 917, true, false);
