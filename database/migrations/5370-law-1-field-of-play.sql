-- 5370: ⚖️ Law 1 — The Field of Play, in the DB and the one place the engine holds the pitch (owner 12/04: "logical order" ·
-- "logical within a group because we are in dev" · "our philosopy is no short cuts or hacks"). First step of layer 1 on the
-- 🗺 Map (the game itself): the Laws the engine never listed, starting at Law 1.
-- Until now the pitch lived as magic numbers in ~40 places (16.5, 20.16, 11, 9.15, 7.32, 2.44, 5.5, 52.5). Now core::Pitch
-- (game/src/core/Pitch.hpp) is built from these rows ("law.1.<code>" in ModelParams) and every place asks it.
-- Numbers checked 12/04 against https://www.theifab.com/laws/latest/the-field-of-play/ (Law 1.1-1.14).
-- in_engine = the engine reads the row. Lines are zero-width in the engine (the 12 cm line is not modelled) and
-- flagposts, line width and the off-field corner marks are listed for the dictionary only.
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (1, 1, 'law-1-field-of-play', 'The Field of Play',
        'The pitch: a rectangle 90-120 m by 45-90 m (100-110 by 64-75 for internationals), touchlines longer than goal lines; the goal area, penalty area, penalty mark and arc, centre circle, corner arcs, flagposts and goals, every line part of the area it bounds.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (1, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 1 The Field of Play (1.1-1.14), https://www.theifab.com/laws/latest/the-field-of-play/ — read 12/04', true);

CREATE TABLE game_law_measures (
  id         serial PRIMARY KEY,
  law_id     smallint NOT NULL REFERENCES game_ref_laws(id),
  code       text NOT NULL,
  title      text NOT NULL,
  what       text NOT NULL,              -- the Law's words, short
  value      numeric NOT NULL,           -- the number we play with
  unit       text NOT NULL DEFAULT 'm',
  law_min    numeric,                    -- the Law's allowed range (NULL = fixed by the Law)
  law_max    numeric,
  in_engine  boolean NOT NULL,           -- read by the engine (core::Pitch for Law 1)
  sort_order smallint NOT NULL,
  UNIQUE (law_id, code)
);
COMMENT ON TABLE game_law_measures IS 'Every number a Law sets (mig 5370). The engine loads them as "law.<number>.<code>" (persistence loadModelParams); in_engine says which it reads.';

INSERT INTO game_law_measures (law_id, code, title, what, value, law_min, law_max, in_engine, sort_order) VALUES
 (1, 'field_length_m', 'Length (touchline)', 'Touchline 90-120 m (internationals 100-110 m), longer than the goal line. Ours: 105 m.', 105, 90, 120, true, 1),
 (1, 'field_width_m', 'Width (goal line)', 'Goal line 45-90 m (internationals 64-75 m). Ours: 68 m.', 68, 45, 90, true, 2),
 (1, 'goal_width_m', 'Goal width', 'Between the inside of the posts.', 7.32, NULL, NULL, true, 3),
 (1, 'goal_height_m', 'Goal height', 'Lower edge of the crossbar to the ground.', 2.44, NULL, NULL, true, 4),
 (1, 'goal_area_m', 'Goal area', 'Lines 5.5 m from the inside of each post, 5.5 m into the field, joined parallel to the goal line.', 5.5, NULL, NULL, true, 5),
 (1, 'penalty_area_m', 'Penalty area', 'Lines 16.5 m from the inside of each post, 16.5 m into the field, joined parallel to the goal line.', 16.5, NULL, NULL, true, 6),
 (1, 'penalty_mark_m', 'Penalty mark', '11 m from the midpoint between the posts.', 11, NULL, NULL, true, 7),
 (1, 'penalty_arc_radius_m', 'Penalty arc', 'Radius from the penalty mark, drawn outside the penalty area.', 9.15, NULL, NULL, true, 8),
 (1, 'centre_circle_radius_m', 'Centre circle', 'Radius round the centre mark.', 9.15, NULL, NULL, true, 9),
 (1, 'corner_arc_radius_m', 'Corner arc', 'Quarter circle from each corner flagpost, inside the field.', 1, NULL, NULL, true, 10),
 (1, 'line_width_max_m', 'Line width', 'All lines the same width, not more than 12 cm; goal lines as wide as the posts. Engine lines are zero-width.', 0.12, NULL, 0.12, false, 11),
 (1, 'post_width_max_m', 'Posts and crossbar', 'Same width and depth, not more than 12 cm, white.', 0.12, NULL, 0.12, false, 12),
 (1, 'flagpost_height_min_m', 'Corner flagposts', 'At least 1.5 m high, non-pointed top and a flag.', 1.5, 1.5, NULL, false, 13),
 (1, 'corner_mark_m', 'Corner distance marks', 'Optional marks off the field, 9.15 m from the corner arc, at right angles to the goal and touchlines.', 9.15, NULL, NULL, false, 14);

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (15, 1, 'lines-belong-to-areas', 'Lines belong to the areas they bound', 'Ball or man on the line of an area → inside it (the box, the goal area, the field).', 'world', 'wired', 1),
 (16, 1, 'crossbar-displaced', 'Crossbar displaced or broken', 'Crossbar out of place → stop play until repaired, restart with a dropped ball; cannot be repaired → abandon the match.', 'referee', 'teaching', 2),
 (17, 1, 'field-fit-to-play', 'The field fit to play', 'Before the match the referee checks the field, markings, goals and flags meet Law 1 → else no match.', 'referee', 'teaching', 3);

-- 🗺 Map: Law 1 is now listed; the Laws row counts measures too.
UPDATE game_taxonomy_categories
   SET holds = 'game_ref_laws (the referee''s Laws) · game_law_measures (every number a Law sets; core::Pitch reads Law 1) · physics settings',
       gap = 'Laws 2, 3, 4, 7, 8, 10 not listed; zones and physics not rows; lines zero-width in the engine'
 WHERE code = 'laws';
COMMIT;
