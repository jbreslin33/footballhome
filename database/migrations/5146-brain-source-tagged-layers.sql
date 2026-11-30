-- 5146: 🧠 the player's brain, slice 1 — SOURCE-TAGGED KNOWLEDGE (game/CONCEPTS.md "The player's brain", owner 11/30).
-- A man's answer for a catalogued concept comes from LAYERS, each tagged with where he got it: body (what he CAN do —
-- caps, never answers), growing up just playing, previous coaches, the current coach. For the situation the layers
-- OFFER answers; the strongest wins and is named ("whose answer?"). Rows, not code: level bands seed every man's layers,
-- a row in game_player_brain_layers overrides one. Pro defaults make the current coach win every concept = today's game
-- (matches unchanged); semi-pro "vibe ball" (habit wins) and youth come later as scale-downs, never targets.
-- The concepts: the 53 the engine plays in the sim (game_engine_behaviours.in_sim) — the shelf rule, never new behaviours.
BEGIN;
CREATE TABLE IF NOT EXISTS game_brain_layer_kinds (
  code text PRIMARY KEY,                 -- body / growing_up / past_coach / current_coach
  title text NOT NULL, plain text NOT NULL,
  offers boolean NOT NULL,               -- false = caps what the others can do (body), never offers an answer
  sort_order int NOT NULL);
INSERT INTO game_brain_layer_kinds (code, title, plain, offers, sort_order) VALUES
 ('body', 'Body', 'what he can physically do — pace, reactions, technique (his ratings); it caps every answer, it never chooses one', false, 1),
 ('growing_up', 'Growing up just playing', 'habits nobody taught him — street and park football; the oldest, most automatic layer', true, 2),
 ('past_coach', 'Previous coaches', 'what earlier coaches drilled into him, stronger the more and the more recently it was trained', true, 3),
 ('current_coach', 'Current coach', 'this coach''s plan and his job in it — the newest layer, thin unless trained and repeated', true, 4)
ON CONFLICT (code) DO UPDATE SET title = EXCLUDED.title, plain = EXCLUDED.plain, offers = EXCLUDED.offers, sort_order = EXCLUDED.sort_order;

CREATE TABLE IF NOT EXISTS game_brain_level_bands (
  code text PRIMARY KEY, title text NOT NULL, plain text NOT NULL, sort_order int NOT NULL);
INSERT INTO game_brain_level_bands (code, title, plain, sort_order) VALUES
 ('pro', 'Professional', 'trained daily for years; the coach''s plan usually wins', 1),
 ('semi_pro', 'Semi-pro', 'trains a few times a week; habits and old coaches usually win — "vibe ball" when the plan is thin', 2),
 ('youth', 'Youth', 'still building every layer', 3)
ON CONFLICT (code) DO UPDATE SET title = EXCLUDED.title, plain = EXCLUDED.plain, sort_order = EXCLUDED.sort_order;

-- the default strength (0–100) of each offering layer at each level, for every concept a man has no row for
CREATE TABLE IF NOT EXISTS game_brain_band_defaults (
  band text NOT NULL REFERENCES game_brain_level_bands(code) ON DELETE CASCADE,
  kind text NOT NULL REFERENCES game_brain_layer_kinds(code) ON DELETE CASCADE,
  strength int NOT NULL CHECK (strength BETWEEN 0 AND 100),
  times_trained int NOT NULL DEFAULT 0,
  note text,
  PRIMARY KEY (band, kind));
INSERT INTO game_brain_band_defaults (band, kind, strength, times_trained, note) VALUES
 ('pro', 'growing_up', 50, 0, 'pros grew up playing too, but years of coaching sit on top'),
 ('pro', 'past_coach', 60, 200, 'academy and earlier clubs'),
 ('pro', 'current_coach', 75, 100, 'trained daily: the plan wins — today''s game'),
 ('semi_pro', 'growing_up', 70, 0, 'the strongest layer at this level'),
 ('semi_pro', 'past_coach', 45, 40, 'some youth coaching, long ago'),
 ('semi_pro', 'current_coach', 30, 6, 'a few sessions a week; set later from Lighthouse film (slice 4)'),
 ('youth', 'growing_up', 40, 0, NULL),
 ('youth', 'past_coach', 20, 10, NULL),
 ('youth', 'current_coach', 35, 30, NULL)
ON CONFLICT (band, kind) DO NOTHING;

-- game_demo_teams.level_band (mig 628, every side 'pro' since mig 1042; Westtown / Lighthouse are West Ham copies) now
-- points at the band list. Lighthouse stays 'pro' until the pro brain is done (pro first; semi-pro is a scale-down).
DO $$ BEGIN
  IF NOT EXISTS (SELECT 1 FROM pg_constraint WHERE conname = 'game_demo_teams_level_band_fkey') THEN
    ALTER TABLE game_demo_teams ADD CONSTRAINT game_demo_teams_level_band_fkey FOREIGN KEY (level_band) REFERENCES game_brain_level_bands(code);
  END IF;
END $$;

-- one man's own layer for one concept (overrides the band default): his source in words, strength, how often trained
CREATE TABLE IF NOT EXISTS game_player_brain_layers (
  team_id int NOT NULL REFERENCES game_demo_teams(id) ON DELETE CASCADE,
  shirt int NOT NULL,
  concept_id int NOT NULL REFERENCES game_concepts(id) ON DELETE CASCADE,
  kind text NOT NULL REFERENCES game_brain_layer_kinds(code),
  strength int NOT NULL CHECK (strength BETWEEN 0 AND 100),
  source text,                           -- e.g. 'Pochettino, Southampton 2013-14', 'futsal as a boy'
  times_trained int NOT NULL DEFAULT 0,
  last_trained date,
  PRIMARY KEY (team_id, shirt, concept_id, kind));

-- the concepts a brain covers: those the engine plays (the shelf rule)
CREATE OR REPLACE VIEW game_brain_concepts AS
  SELECT DISTINCT b.concept_id FROM game_engine_behaviours b WHERE b.in_sim AND b.concept_id IS NOT NULL;

-- every man × every brain concept × every offering layer: his row, else his level's default
CREATE OR REPLACE VIEW game_player_brain_offers AS
  SELECT p.team_id, p.shirt, bc.concept_id, k.code AS kind, k.sort_order,
         coalesce(l.strength, d.strength) AS strength, coalesce(l.times_trained, d.times_trained) AS times_trained,
         l.source, l.last_trained, (l.team_id IS NOT NULL) AS own_row
    FROM game_demo_players p JOIN game_demo_teams t ON t.id = p.team_id
    CROSS JOIN game_brain_concepts bc
    JOIN game_brain_layer_kinds k ON k.offers
    LEFT JOIN game_brain_band_defaults d ON d.band = t.level_band AND d.kind = k.code
    LEFT JOIN game_player_brain_layers l ON l.team_id = p.team_id AND l.shirt = p.shirt AND l.concept_id = bc.concept_id AND l.kind = k.code;

-- whose answer: the strongest offer wins (ties → the newer layer); slice 4 adds adherence (level, times trained, time at club)
CREATE OR REPLACE VIEW game_player_brain_winner AS
  SELECT DISTINCT ON (team_id, shirt, concept_id) team_id, shirt, concept_id, kind AS winner, strength,
         (SELECT max(o2.strength) FROM game_player_brain_offers o2
           WHERE o2.team_id = o.team_id AND o2.shirt = o.shirt AND o2.concept_id = o.concept_id AND o2.kind <> o.kind) AS runner_up
    FROM game_player_brain_offers o
   ORDER BY team_id, shirt, concept_id, strength DESC, sort_order DESC;
COMMIT;
