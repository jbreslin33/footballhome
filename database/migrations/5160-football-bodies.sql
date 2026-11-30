-- 5160: 🏛 Sources — the governing bodies as entities (owner 11/30: "we need federations, and then the confederations too … we
-- also need 1 pill that says fifa … and what fifa says"): FIFA → the six confederations → the federations (game_federations,
-- by confederation) → clubs. Each says what it publishes on how the game is played (principles / game model / moments);
-- what it says lands as game_source_principles entries linked to the common principles, like every other source.
BEGIN;
CREATE TABLE IF NOT EXISTS game_football_bodies (
  code text PRIMARY KEY,
  kind text NOT NULL CHECK (kind IN ('world', 'confederation')),
  name text NOT NULL, region text,
  principles_status text NOT NULL DEFAULT 'not_searched' CHECK (principles_status IN ('found', 'partial', 'known', 'not_published', 'not_searched')),
  source_id int REFERENCES game_sources(id) ON DELETE SET NULL,
  url text, note text NOT NULL DEFAULT '', sort_order int NOT NULL DEFAULT 0);
INSERT INTO game_football_bodies (code, kind, name, region, sort_order) VALUES
 ('FIFA', 'world', 'FIFA — Fédération Internationale de Football Association', 'the world', 0),
 ('UEFA', 'confederation', 'UEFA — Union of European Football Associations', 'Europe', 1),
 ('CONMEBOL', 'confederation', 'CONMEBOL — South American Football Confederation', 'South America', 2),
 ('CONCACAF', 'confederation', 'CONCACAF — North, Central America and Caribbean', 'North & Central America, Caribbean', 3),
 ('CAF', 'confederation', 'CAF — Confederation of African Football', 'Africa', 4),
 ('AFC', 'confederation', 'AFC — Asian Football Confederation', 'Asia', 5),
 ('OFC', 'confederation', 'OFC — Oceania Football Confederation', 'Oceania', 6)
ON CONFLICT (code) DO NOTHING;
-- CONMEBOL's manual is already a source (Manual Orientador, Principios Tácticos del Juego)
UPDATE game_football_bodies SET principles_status = 'known', source_id = (SELECT id FROM game_sources WHERE title LIKE 'CONMEBOL (confederation%' LIMIT 1),
  note = 'CONMEBOL Evolución — Manual Orientador: its tactical principles of play are in the taxonomy' WHERE code = 'CONMEBOL' AND source_id IS NULL;
DO $$ BEGIN
  IF NOT EXISTS (SELECT 1 FROM pg_constraint WHERE conname = 'game_federations_confederation_fkey')
     AND NOT EXISTS (SELECT 1 FROM game_federations f WHERE NOT EXISTS (SELECT 1 FROM game_football_bodies b WHERE b.code = f.confederation)) THEN
    ALTER TABLE game_federations ADD CONSTRAINT game_federations_confederation_fkey FOREIGN KEY (confederation) REFERENCES game_football_bodies(code);
  END IF;
END $$;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — tab sources', 'taxonomy', 'tab_sources', '🏛 Sources', 899, true, false),
 ('Football', 'Taxonomy — sources lead', 'taxonomy', 'src_lead', 'Every source the taxonomy draws on, organised: FIFA → the confederations → the federations → clubs, then books, coaches and analyses. Each says what it publishes on how the game is played; its principles land as entries linked to the common principles — the more sources name one, the more it is the common ground.', 900, true, false),
 ('Football', 'Taxonomy — sources fifa', 'taxonomy', 'src_k_world', '🌍 FIFA', 901, true, false),
 ('Football', 'Taxonomy — sources confederations', 'taxonomy', 'src_k_confederation', '🗺 Confederations', 902, true, false),
 ('Football', 'Taxonomy — sources federations', 'taxonomy', 'src_k_federation', '🏳 Federations', 903, true, false),
 ('Football', 'Taxonomy — sources clubs', 'taxonomy', 'src_k_club', '🏟 Clubs', 904, true, false),
 ('Football', 'Taxonomy — sources books', 'taxonomy', 'src_k_book', '📚 Books', 905, true, false),
 ('Football', 'Taxonomy — sources coaches', 'taxonomy', 'src_k_coach', '🧑‍🏫 Coaches', 906, true, false),
 ('Football', 'Taxonomy — sources analyses', 'taxonomy', 'src_k_analysis', '🔎 Analyses', 907, true, false),
 ('Football', 'Taxonomy — sources fh', 'taxonomy', 'src_k_fh', '🏠 Ours', 908, true, false),
 ('Football', 'Taxonomy — sources gives', 'taxonomy', 'src_gives', '{p} principle entries · {f} formation names · {s} style entries · {m} game models', 909, true, false),
 ('Football', 'Taxonomy — sources none', 'taxonomy', 'src_gives_none', 'nothing in the taxonomy from it yet', 910, true, false),
 ('Football', 'Taxonomy — body status found', 'taxonomy', 'fed_partial', 'Partly — coaching material, no explicit list', 911, true, false);
COMMIT;
