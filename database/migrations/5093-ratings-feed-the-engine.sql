-- 5093: ratings feed the game from the start (owner 11/28: "we definitely need ratings to feed game … they can be
-- standard and no clear fav but they should be built in right from beginning" · "the stats … from 2015/16 have baked
-- in that teams and players are diff ratings").
--   1. ONE attribute vocabulary — the registry game_attributes: the classes' finishing / marking / reading become
--      shooting / tackling / anticipation; the registry gains pressing, positioning, heading.
--   2. game_rating_effects: which attribute moves which engine number, per rating point off 70. 70 = the 2015/16
--      league-average player the engine is fitted to, so 70 plays exactly as today. Every per_point starts at 0
--      (no favourite, goldens unchanged); each is set when its spread is fitted to the real between-player /
--      between-team spread of 2015/16 — the averages must not move.
--   3. game_team_ratings(team): every man (engine order, bench too) × every attribute, from his player class chain;
--      unrated = 70.
--   4. status 'wired' = it has an effect row (it reaches the engine); the rest 'teaching'.
BEGIN;
-- 1
INSERT INTO game_attributes (code, name, category, description, scales, sort_order, status) VALUES
 ('pressing', 'Pressing', 'mental', 'How hard and how well he closes the man on the ball down.', '0-100', 127, 'teaching'),
 ('positioning', 'Positioning', 'mental', 'Where he stands without the ball: his place in the shape.', '0-100', 128, 'teaching'),
 ('heading', 'Heading', 'technical', 'Winning and directing the ball with his head.', '0-100', 129, 'teaching')
ON CONFLICT (code) DO NOTHING;
UPDATE game_class_vars SET var = CASE var WHEN 'finishing' THEN 'shooting' WHEN 'marking' THEN 'tackling' WHEN 'reading' THEN 'anticipation'
                                          WHEN 'demand:finishing' THEN 'demand:shooting' WHEN 'demand:marking' THEN 'demand:tackling'
                                          WHEN 'demand:reading' THEN 'demand:anticipation' END
 WHERE var IN ('finishing', 'marking', 'reading', 'demand:finishing', 'demand:marking', 'demand:reading');
UPDATE game_class_member_types SET name = CASE name WHEN 'finishing' THEN 'shooting' WHEN 'marking' THEN 'tackling' ELSE 'anticipation' END
 WHERE kind = 'var' AND name IN ('finishing', 'marking', 'reading');
DO $$
DECLARE src text;
BEGIN
  src := pg_get_functiondef('game_refresh_player_roles'::regproc);
  IF position('''finishing''' IN src) = 0 THEN RAISE EXCEPTION 'roles attribute list not found'; END IF;
  src := regexp_replace(src, 'v\.var IN \([^)]*''goalkeeping''\)', 'v.var IN (SELECT code FROM game_attributes)');
  EXECUTE src;
  src := pg_get_functiondef('game_refresh_player_knows'::regproc);
  IF position('v.var = ''reading''' IN src) = 0 THEN RAISE EXCEPTION 'knows reading not found'; END IF;
  EXECUTE replace(src, 'v.var = ''reading''', 'v.var = ''anticipation''');
END $$;

-- 2
CREATE TABLE game_rating_effects (
  attribute text NOT NULL REFERENCES game_attributes(code) ON UPDATE CASCADE,
  field text NOT NULL,             -- the engine number: max_speed_mps or a core/PlayerSkill field
  per_point numeric NOT NULL DEFAULT 0,   -- added per rating point above 70 (negative = a better man has less of it)
  note text NOT NULL DEFAULT '',
  PRIMARY KEY (attribute, field)
);
INSERT INTO game_rating_effects (attribute, field, note) VALUES
 ('pace', 'max_speed_mps', 'top speed, m/s a point (base 9.2)'),
 ('anticipation', 'perception_delay_ticks', 'ticks he reacts late (fewer = better: a negative per_point)'),
 ('passing', 'kick_angle_err_deg', 'a pass''s direction error (negative per_point)'),
 ('passing', 'kick_power_err_pct', 'its weight error (negative per_point)'),
 ('shooting', 'shot_angle_err_deg', 'a shot''s direction error (negative per_point)'),
 ('shooting', 'shot_power_err_pct', 'its power error (negative per_point)'),
 ('first_touch', 'control_speed_mps', 'the fastest ball his first touch holds'),
 ('first_touch', 'control_settle_ms', 'his control touch at rest (negative per_point)'),
 ('first_touch', 'intercept_control_pct', 'a cut-out pass he keeps'),
 ('tackling', 'tackle_success_pct', 'a dive in reach wins it'),
 ('goalkeeping', 'keeper_fumble_pct', 'a catch spills (negative per_point)'),
 ('power', 'kick_range_m', 'the longest ball he can hit');

-- 3
CREATE OR REPLACE FUNCTION game_team_ratings(p_team text)
RETURNS TABLE(ord integer, shirt integer, attribute text, rating integer, rated boolean) LANGUAGE sql STABLE AS $$
  WITH men AS (SELECT p.*, row_number() OVER (ORDER BY p.lineup_slot NULLS LAST, p.shirt)::int - 1 AS o
                 FROM game_demo_players p JOIN game_demo_teams t ON t.id = p.team_id WHERE t.name = p_team)
  SELECT m.o, m.shirt, a.code, coalesce((game_class_var(m.player_class_id, a.code) #>> '{}')::numeric::int, 70),
         game_class_var(m.player_class_id, a.code) IS NOT NULL
    FROM men m CROSS JOIN game_attributes a ORDER BY m.o, a.sort_order
$$;

-- 4
UPDATE game_attributes SET status = CASE WHEN code IN (SELECT attribute FROM game_rating_effects) THEN 'wired' ELSE 'teaching' END;

SELECT game_refresh_player_roles();
SELECT game_refresh_player_knows();
COMMIT;
