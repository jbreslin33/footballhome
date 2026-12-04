-- 5344: the taxonomy map's "built" from the engine itself, and "fires" from a real 90 (game-brains.md §10c slice 1; owner
-- 12/03 "turn the taxonomy in db into c++ … and have it live in game" · "yes" to the plan).
--
-- The engine's behaviours are now FH_BEHAVIOUR(<code>) markers whose codes are generated from game_engine_behaviours
-- (scripts/taxonomy/gen_taxonomy.py → game/src/taxonomy/Taxonomy.gen.hpp): a marker with no row does not compile, a row
-- with no marker fails the image build. So "a concept has engine code" is now a fact the build enforces, and the map
-- counts it instead of the hand-set game_concepts.status = 'wired' (found 12/03: of 80 concepts marked wired only 37 had
-- code; 24 marked queued had code).
--
-- Each marker also counts how often it runs. fh-game-match with GAME_HITS_OUT writes the counts after a harness run;
-- scripts/taxonomy/load_hits.py turns them into a migration (one run + its hits). "Fires" = a behaviour of the concept
-- ran at least once in the latest run — built but switched off (Marking, the mined pieces) shows as built, not firing.
BEGIN;

CREATE TABLE game_engine_behaviour_runs (
  id        serial PRIMARY KEY,
  run_at    timestamptz NOT NULL,
  source_db text NOT NULL,                -- the DB the harness read physics from (fh_game_scratch)
  matches   integer NOT NULL,
  ticks     bigint NOT NULL,              -- all matches together, 30 a second
  teams     text NOT NULL DEFAULT '',
  git_rev   text NOT NULL DEFAULT '',
  note      text NOT NULL DEFAULT ''
);

CREATE TABLE game_engine_behaviour_hits (
  run_id integer NOT NULL REFERENCES game_engine_behaviour_runs(id) ON DELETE CASCADE,
  code   text NOT NULL REFERENCES game_engine_behaviours(code) ON DELETE CASCADE ON UPDATE CASCADE,
  hits   bigint NOT NULL,
  PRIMARY KEY (run_id, code)
);

-- Each behaviour against the latest run: its hits there (NULL = no run yet, or the behaviour is newer than the run).
CREATE VIEW game_engine_behaviour_latest AS
SELECT b.code, b.concept_id, b.other_concepts, h.hits, r.id AS run_id, r.run_at
  FROM game_engine_behaviours b
  LEFT JOIN LATERAL (SELECT id, run_at FROM game_engine_behaviour_runs ORDER BY run_at DESC, id DESC LIMIT 1) r ON true
  LEFT JOIN game_engine_behaviour_hits h ON h.run_id = r.id AND h.code = b.code;

-- Each concept: does the engine have code for it (a behaviour names it, first or among its others), and did that code run
-- in the latest harness run.
CREATE VIEW game_concept_engine AS
SELECT c.id AS concept_id, c.name,
       count(l.code) > 0 AS has_code,
       coalesce(bool_or(l.hits > 0), false) AS fires,
       coalesce(sum(l.hits), 0) AS hits
  FROM game_concepts c
  LEFT JOIN game_engine_behaviour_latest l
         ON l.concept_id = c.id
         OR c.name = ANY (regexp_split_to_array(coalesce(l.other_concepts, ''), '\s*,\s*'))
 GROUP BY c.id, c.name;

ALTER TABLE game_taxonomy_categories ADD COLUMN fires_sql text, ADD COLUMN fires_means text NOT NULL DEFAULT '';

UPDATE game_taxonomy_categories SET
  built_sql = 'SELECT count(*) FROM game_concepts c JOIN game_concept_engine e ON e.concept_id = c.id WHERE ' || v.cond || ' AND e.has_code',
  fires_sql = 'SELECT count(*) FROM game_concepts c JOIN game_concept_engine e ON e.concept_id = c.id WHERE ' || v.cond || ' AND e.fires',
  built_means = 'engine code marks it (FH_BEHAVIOUR)',
  fires_means = 'its code ran in the latest real-90 harness run'
  FROM (VALUES
    ('team-tactics', 'c.family IN (''team'', ''group'') AND c.kind <> ''call'' AND c.moment <> ''set_piece'''),
    ('decisions',    'c.family IN (''individual'', ''keeper'') AND c.kind <> ''call'' AND c.moment <> ''set_piece'''),
    ('calls',        'c.kind = ''call'''),
    ('set-pieces',   'c.moment = ''set_piece''')
  ) AS v(code, cond)
 WHERE game_taxonomy_categories.code = v.code;

UPDATE game_taxonomy_categories SET
  built_sql = 'SELECT count(DISTINCT cp.principle_id) FROM game_concept_principles cp JOIN game_concept_engine e ON e.concept_id = cp.concept_id WHERE e.has_code',
  fires_sql = 'SELECT count(DISTINCT cp.principle_id) FROM game_concept_principles cp JOIN game_concept_engine e ON e.concept_id = cp.concept_id WHERE e.fires',
  built_means = 'a concept that carries it out has engine code',
  fires_means = 'that code ran in the latest real-90 harness run'
 WHERE code = 'principles';

CREATE OR REPLACE FUNCTION game_taxonomy_map() RETURNS json LANGUAGE plpgsql STABLE AS $$
DECLARE r record; out json[] := '{}'; l bigint; b bigint; m bigint; f bigint;
BEGIN
  FOR r IN SELECT * FROM game_taxonomy_categories ORDER BY sort_order LOOP
    l := NULL; b := NULL; m := NULL; f := NULL;
    IF r.listed_sql   IS NOT NULL THEN EXECUTE r.listed_sql   INTO l; END IF;
    IF r.built_sql    IS NOT NULL THEN EXECUTE r.built_sql    INTO b; END IF;
    IF r.measured_sql IS NOT NULL THEN EXECUTE r.measured_sql INTO m; END IF;
    IF r.fires_sql    IS NOT NULL THEN EXECUTE r.fires_sql    INTO f; END IF;
    out := out || json_build_object('code', r.code, 'title', r.title, 'definition', r.definition, 'examples', r.examples,
                                    'tab', r.tab, 'holds', r.holds, 'gap', r.gap, 'listed', l, 'built', b,
                                    'built_means', r.built_means, 'measured', m, 'fires', f, 'fires_means', r.fires_means);
  END LOOP;
  RETURN array_to_json(out);
END $$;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', 'Taxonomy — map: fires in a real 90', 'taxonomy', 'map_fires', 'fires', 942, true, false
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'taxonomy' AND m.tier = 'map_fires');

INSERT INTO schema_migrations (filename) VALUES ('5344-taxonomy-engine-registry.sql') ON CONFLICT DO NOTHING;
COMMIT;
