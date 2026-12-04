-- 5265: 🗺 The taxonomy map — every category of football in one list, live from the DB (owner 12/03: "list all things
-- in football right? … player ratings … player roles … lay it out. all things in the taxonomy. then we can categorize and
-- figure out the c++ and db" · "db first right?" · "if its in db then we can track its c++ and its implementation in
-- engine right?" · "make the map in db. then i can view on fh page" · "then we can debate the live map" · "then edit,
-- implement, repeat").
-- One row per category: what it is, the page tab that lists it, what we hold, what is missing, and how to count it.
-- The counts are SQL kept on the row (listed / built in the engine / measured against real data) and run live by
-- game_taxonomy_map(), so the map can never go stale; NULL = no honest way to count it yet.
BEGIN;

CREATE TABLE game_taxonomy_categories (
  id           serial PRIMARY KEY,
  code         text NOT NULL UNIQUE,
  title        text NOT NULL,
  definition   text NOT NULL,
  examples     text NOT NULL DEFAULT '',
  tab          text,                       -- #football-taxonomy tab that lists its rows
  holds        text NOT NULL DEFAULT '',   -- where it lives today
  gap          text NOT NULL DEFAULT '',   -- what is missing
  listed_sql   text,
  built_sql    text,
  built_means  text NOT NULL DEFAULT '',
  measured_sql text,
  sort_order   smallint NOT NULL
);

INSERT INTO game_taxonomy_categories (code, title, definition, examples, tab, holds, gap, listed_sql, built_sql, built_means, measured_sql, sort_order) VALUES
 ('laws', 'The game itself', 'The Laws, the pitch and its lines and zones, the ball and physics, the referee: what football IS, the same for every team.',
  'offside, fouls, restarts, thirds, channels, half-spaces', 'laws',
  'game_ref_laws (the referee''s Laws) · Pitch class in the engine · physics settings',
  '10 of the 17 Laws listed; zones and physics not rows',
  'SELECT count(*) FROM game_ref_laws', 'SELECT count(*) FROM game_ref_laws WHERE status = ''wired''', 'Law wired in the engine', NULL, 1),
 ('moments', 'Moments', 'The phase the game is in: we have it, they have it, we just won it, we just lost it, a set piece.',
  'in possession, out of possession, to attack, to defend, set piece', NULL, 'game_moments', '',
  'SELECT count(*) FROM game_moments', NULL, '', NULL, 2),
 ('principles', 'Principles of play', 'What any team tries to achieve — general, operational, fundamental, sub and sub-sub (children under parents). Never executed: concepts carry them out.',
  'Penetration, Pressure, Cover, Width, Delay', 'principles', 'game_play_principles + sources + concept links (game_concept_principles)', '',
  'SELECT count(*) FROM game_play_principles',
  'SELECT count(DISTINCT cp.principle_id) FROM game_concept_principles cp JOIN game_concepts c ON c.id = cp.concept_id WHERE c.status = ''wired''',
  'at least one concept that carries it out is built', NULL, 3),
 ('formations', 'Formations and shapes', 'Where the eleven stand: the family (4-3-3) and the board layouts; a second shape in possession.',
  '4-3-3, 4-2-3-1, 3-5-2, 5-4-1', 'formations', 'game_formation_families + formations (board layouts the engine plays)',
  'no in-possession second shape', 'SELECT count(*) FROM game_formation_families', 'SELECT count(*) FROM formations', 'board layouts the engine can play', NULL, 4),
 ('roles', 'Player roles', 'The job a player does in his position — the same spot played different ways.',
  'box-to-box, regista, mezzala, false 9, inverted full-back, ball-playing centre-back, sweeper keeper, target man, poacher', 'roles',
  'game_roles (10 generic) · 270 per-manager job slots (game_classes kind slot)', 'no role catalogue: box-to-box, regista, mezzala … are not rows',
  'SELECT count(*) FROM game_roles', NULL, '', NULL, 5),
 ('styles', 'Styles', 'The axes a team can sit anywhere on (block height, tempo, man or zone) and the named styles made of them.',
  'gegenpressing, tiki-taka, low block, direct', 'styles', 'game_style_dimensions (axes) + game_styles (named)', '',
  'SELECT (SELECT count(*) FROM game_style_dimensions) + (SELECT count(*) FROM game_styles)', NULL, '', NULL, 6),
 ('game-models', 'Game models', 'A coach''s whole plan: what he puts first, the settings he picks, the pieces his players hold.',
  'Klopp''s Liverpool, Simeone''s Atlético, our club model', 'models', 'game_models + game_model_principles + game_model_pieces + game_beliefs', '',
  'SELECT count(*) FROM game_models', 'SELECT count(DISTINCT model_id) FROM game_model_pieces', 'has pieces (situation → action)', NULL, 7),
 ('team-tactics', 'Team and group tactics', 'Moves several players make together.',
  'traps, overloads, rotations, rest-defence shapes, press as a unit', 'concepts', 'game_concepts (family team / group)',
  'mixed in with techniques, shapes and style settings — to sort',
  'SELECT count(*) FROM game_concepts WHERE family IN (''team'', ''group'') AND kind <> ''call'' AND moment <> ''set_piece''',
  'SELECT count(*) FROM game_concepts WHERE family IN (''team'', ''group'') AND kind <> ''call'' AND moment <> ''set_piece'' AND status = ''wired''',
  'concept wired in the engine', NULL, 8),
 ('decisions', 'Individual decisions', 'One player''s brain pieces: in this situation → do this.',
  'track the runner, jump the pass to your man, counter or keep it', 'concepts', 'game_concepts (family individual / keeper)',
  'mixed in with techniques and style settings — to sort',
  'SELECT count(*) FROM game_concepts WHERE family IN (''individual'', ''keeper'') AND kind <> ''call'' AND moment <> ''set_piece''',
  'SELECT count(*) FROM game_concepts WHERE family IN (''individual'', ''keeper'') AND kind <> ''call'' AND moment <> ''set_piece'' AND status = ''wired''',
  'concept wired in the engine', 'SELECT count(DISTINCT m.concept) FROM game_concept_measures m JOIN game_concepts c ON c.name = m.concept WHERE c.family IN (''individual'', ''keeper'')', 9),
 ('brain', 'The player''s brain', 'How a player reads and chooses: what he sees, the state machines he runs, the pieces he holds or lacks.',
  'what he sees, possession read, press arrival, beliefs', 'machines', 'game_machines + game_machine_states · perception settings · game_player_pieces', '',
  'SELECT count(*) FROM game_machines', 'SELECT count(*) FROM game_machines WHERE status = ''engine''', 'machine in the engine', NULL, 10),
 ('techniques', 'Techniques', 'How the body and the ball do it — the execution, its quality from the player''s ratings.',
  'pass types, first touch, tackle, header, shot, dive', 'techniques', 'game_techniques (families → groups → techniques)', '',
  'SELECT count(*) FROM game_techniques WHERE node = ''technique''', 'SELECT count(*) FROM game_techniques WHERE node = ''technique'' AND status = ''wired''',
  'technique wired in the engine', NULL, 11),
 ('ratings', 'Player attributes and ratings', 'How good a player is: physical, technical, mental, keeper — and a rating per technique and per role.',
  'pace, passing, anticipation, composure, heading', 'ratings', 'game_attributes · role ratings · real-record fits (aerial, tackles, keeper reach)',
  'per-technique ratings mostly not rows yet',
  'SELECT count(*) FROM game_attributes', 'SELECT count(*) FROM game_attributes WHERE status = ''wired''', 'attribute the engine reads', NULL, 12),
 ('calls', 'Communication', 'What players tell each other — it changes what the other one knows.',
  'man on, time, turn, squeeze, line', 'concepts', 'game_concepts (kind call)', '',
  'SELECT count(*) FROM game_concepts WHERE kind = ''call''', 'SELECT count(*) FROM game_concepts WHERE kind = ''call'' AND status = ''wired''', 'call wired in the engine', NULL, 13),
 ('set-pieces', 'Set-piece routines', 'Rehearsed restarts, attacking and defending.',
  'corner ring, short corner, zonal corners, the wall', 'concepts', 'game_concepts (moment set piece)', 'no routines in the engine yet',
  'SELECT count(*) FROM game_concepts WHERE moment = ''set_piece''', 'SELECT count(*) FROM game_concepts WHERE moment = ''set_piece'' AND status = ''wired''', 'routine wired in the engine', NULL, 14),
 ('coaching', 'Coaching and training', 'How football is taught: exercises, sessions, the ladder from U10 to pro, the coaching books.',
  'rondos, play-practice-play, small-sided games', 'learning', 'exercises · coaching_book_patterns', '',
  'SELECT count(*) FROM exercises', NULL, '', NULL, 15),
 ('sources', 'Sources', 'Where every entry comes from: FIFA and federations, books, coaches, data.',
  'FIFA, KNVB, Bielsa books, StatsBomb', 'sources', 'game_sources', '',
  'SELECT count(*) FROM game_sources', NULL, '', NULL, 16),
 ('measures', 'Real-data measures', 'What we check the sim against: real match events and tracking.',
  'StatsBomb PL 15/16, DFL tracking, PPDA, cross depth', 'measures', 'game_concept_measures · benchmark scripts', 'benchmark scripts are not rows',
  'SELECT count(*) FROM game_concept_measures', NULL, '', NULL, 17);

CREATE OR REPLACE FUNCTION game_taxonomy_map() RETURNS json LANGUAGE plpgsql STABLE AS $$
DECLARE r record; out json[] := '{}'; l bigint; b bigint; m bigint;
BEGIN
  FOR r IN SELECT * FROM game_taxonomy_categories ORDER BY sort_order LOOP
    l := NULL; b := NULL; m := NULL;
    IF r.listed_sql   IS NOT NULL THEN EXECUTE r.listed_sql   INTO l; END IF;
    IF r.built_sql    IS NOT NULL THEN EXECUTE r.built_sql    INTO b; END IF;
    IF r.measured_sql IS NOT NULL THEN EXECUTE r.measured_sql INTO m; END IF;
    out := out || json_build_object('code', r.code, 'title', r.title, 'definition', r.definition, 'examples', r.examples,
                                    'tab', r.tab, 'holds', r.holds, 'gap', r.gap, 'listed', l, 'built', b,
                                    'built_means', r.built_means, 'measured', m);
  END LOOP;
  RETURN array_to_json(out);
END $$;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'taxonomy', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Taxonomy — tab: the map',             'tab_map',      '🗺 Map', 934),
    ('Taxonomy — map intro',                'map_intro',    'Everything in football, one row per category, counted live from the database: how many are listed, how many are built in the engine, how many are measured against real data. Tap a row to open its tab.', 935),
    ('Taxonomy — map: listed',              'map_listed',   'listed', 936),
    ('Taxonomy — map: built in the engine', 'map_built',    'built', 937),
    ('Taxonomy — map: measured',            'map_measured', 'measured', 938),
    ('Taxonomy — map: what we hold',        'map_holds',    'Held in', 939),
    ('Taxonomy — map: what is missing',     'map_gap',      'Missing', 940),
    ('Taxonomy — map: examples',            'map_examples', 'e.g.', 941)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'taxonomy' AND m.tier = v.tier);
COMMIT;
