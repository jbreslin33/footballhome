-- 5071 (2026-11-28): the FULL role vocabulary (owner 11/28: "you keep saying it will explode lol but lets game it out" · "the
-- game is complex lol" · "like oh well dna has a lot to it so lets leave parts out lol"). 50 roles across the positions, with
-- Forward above Striker + Winger, The 9 / The 10 / Second striker as real classes (a False 9 IS a 9 and PLAYS LIKE a 10), and
-- LINKS for every relation that is not "is a": plays like · overlaps · defined against. Numbers stay tags, by convention
-- ("ar:5" = the Argentine 5, a holding midfielder; plain = the common English numbering).
BEGIN;
CREATE TABLE game_class_links (
  from_id integer NOT NULL REFERENCES game_classes(id) ON DELETE CASCADE, to_id integer NOT NULL REFERENCES game_classes(id) ON DELETE CASCADE,
  kind text NOT NULL CHECK (kind IN ('plays_like', 'overlaps', 'defined_against', 'same_name')), note text NOT NULL DEFAULT '',
  PRIMARY KEY (from_id, to_id, kind));
CREATE FUNCTION pg_temp.role(c text, t text, parent text, n text, tags text[], so int, how text DEFAULT NULL, cid int DEFAULT NULL) RETURNS void AS $$
  WITH r AS (INSERT INTO game_classes (kind, code, title, parent_id, note, sort_order)
             VALUES ('role', c, t, (SELECT id FROM game_classes WHERE code = parent), n, so) RETURNING id),
       tg AS (INSERT INTO game_class_tags (class_id, tag) SELECT r.id, x FROM r, unnest(tags) x RETURNING class_id)
  INSERT INTO game_class_methods (class_id, position, method, machine_code, state_code, concept_id, how)
  SELECT id, '', 'signature', NULL, NULL, cid::smallint, how FROM r WHERE how IS NOT NULL $$ LANGUAGE sql;
CREATE FUNCTION pg_temp.reparent(c text, parent text) RETURNS void AS $$
  UPDATE game_classes SET parent_id = (SELECT id FROM game_classes WHERE code = parent) WHERE code = c $$ LANGUAGE sql;
CREATE FUNCTION pg_temp.link(a text, b text, k text, n text DEFAULT '') RETURNS void AS $$
  INSERT INTO game_class_links (from_id, to_id, kind, note) SELECT x.id, y.id, k, n FROM game_classes x, game_classes y WHERE x.code = a AND y.code = b $$ LANGUAGE sql;

-- the front line: Forward above Striker and Winger; The 9 and the Second striker under Striker
SELECT pg_temp.role('r_forward', 'Forward', NULL, 'The front line — a coach''s "front three" are all forwards: strikers and wide forwards.', '{}', 199);
SELECT pg_temp.reparent('r_striker', 'r_forward'); SELECT pg_temp.reparent('r_winger', 'r_forward');
SELECT pg_temp.role('r_the9', 'The 9 (centre-forward)', 'r_striker', 'The striker who leads the line, in the middle, on the last defender.', '{9}', 300, 'lead the line: pin the centre-backs, run in behind, finish', 184);
SELECT pg_temp.reparent('r_false9', 'r_the9'); SELECT pg_temp.reparent('r_target_man', 'r_the9');
SELECT pg_temp.reparent('r_poacher', 'r_the9'); SELECT pg_temp.reparent('r_pressing_forward', 'r_the9');
SELECT pg_temp.role('r_second_striker', 'Second striker (9½)', 'r_striker', 'Plays off the 9, between the 9 and the 10.', '{9,10}', 301, 'play off the 9: drop between the lines, arrive late', 40);
SELECT pg_temp.role('r_advanced_forward', 'Advanced forward', 'r_the9', 'Always on the last line, running in behind.', '{9}', 302, 'run in behind the high line', 180);
SELECT pg_temp.role('r_deep_lying_forward', 'Deep-lying forward', 'r_the9', 'Comes short to link play, holds it up.', '{9}', 303, 'drop to link play, lay it off', 94);
SELECT pg_temp.role('r_complete_forward', 'Complete forward', 'r_the9', 'Does everything: holds up, runs in behind, creates, finishes.', '{9}', 304, 'hold up, run, create and finish');
SELECT pg_temp.role('r_trequartista_fwd', 'Trequartista (as a forward)', 'r_second_striker', 'A free forward who drifts to create — no defensive duty.', '{9,10}', 305, 'drift free between the lines to create', 93);

-- the 10
SELECT pg_temp.role('r_the10', 'The 10 (playmaker)', 'r_am', 'The creator in the hole behind the striker.', '{10}', 310, 'find the pocket and make the last pass', 226);
SELECT pg_temp.reparent('r_trequartista', 'r_the10');
SELECT pg_temp.role('r_enganche', 'Enganche', 'r_the10', 'The static hook between midfield and attack — everything goes through him.', '{10}', 311, 'stay in the hole and receive everything', 93);
SELECT pg_temp.role('r_advanced_playmaker_am', 'Advanced playmaker (in the hole)', 'r_the10', 'Roams from the 10 to create.', '{10}', 312, 'roam to find space and create', 93);

-- the rest of the vocabulary
SELECT pg_temp.role('r_no_nonsense_cb', 'No-nonsense centre-back', 'r_cb', 'Defends first: clears, heads, never risks it.', '{4,5}', 320, 'clear it — no risks', 128);
SELECT pg_temp.role('r_wide_cb', 'Wide centre-back (back three)', 'r_cb', 'The outside centre-back of a three: steps out wide, covers the wing-back.', '{4,5}', 321, 'step out wide when the wing-back jumps', 247);
SELECT pg_temp.role('r_inverted_wing_back', 'Inverted wing-back', 'r_wing_back', 'A wing-back who comes inside with the ball.', '{2,3}', 322, 'come inside into midfield with the ball', 211);
SELECT pg_temp.role('r_complete_wing_back', 'Complete wing-back', 'r_wing_back', 'The flank''s whole attack: overlaps, crosses, creates.', '{2,3}', 323, 'overlap, cross and create', 41);
SELECT pg_temp.role('r_no_nonsense_fb', 'No-nonsense full-back', 'r_fb', 'Stays home and defends.', '{2,3}', 324, 'stay home: defend the wing', 10);
SELECT pg_temp.role('r_half_back', 'Half-back', 'r_pivot', 'Drops between the centre-backs to make a back three.', '{6}', 325, 'drop between the centre-backs in build-up', 37);
SELECT pg_temp.role('r_segundo_volante', 'Segundo volante', 'r_pivot', 'A holding midfielder who breaks forward late.', '{6,8}', 326, 'break forward late from deep', 236);
SELECT pg_temp.role('r_dm_ball_winner', 'Ball-winning holding midfielder', 'r_pivot', 'Wins it in front of the back four.', '{6}', 327, 'win it back in front of the back four', 20);
SELECT pg_temp.role('r_carrilero', 'Carrilero', 'r_cm', 'Shuttles sideways to cover the flank.', '{8}', 328, 'shuttle across to cover the flank', 118);
SELECT pg_temp.role('r_advanced_playmaker_cm', 'Advanced playmaker (from midfield)', 'r_cm', 'Creates from an 8''s position.', '{8,10}', 329, 'find the half-space pocket and create', 93);
SELECT pg_temp.role('r_roaming_playmaker', 'Roaming playmaker', 'r_cm', 'Goes wherever the ball needs him, box to box, creating.', '{8}', 330, 'roam to wherever the ball is', 227);
SELECT pg_temp.role('r_wide_mid', 'Wide midfielder', 'r_winger', 'The wide man of a midfield four: works both ways.', '{7,11}', 331, 'track back and give the width', 1);
SELECT pg_temp.role('r_defensive_winger', 'Defensive winger', 'r_winger', 'A winger who defends first.', '{7,11}', 332, 'track their full-back all the way', 121);
SELECT pg_temp.role('r_raumdeuter', 'Raumdeuter', 'r_winger', 'The space investigator: drifts into the gaps to score.', '{7,11,9}', 333, 'drift into the space nobody marks', 30);
SELECT pg_temp.role('r_wide_target_man', 'Wide target man', 'r_winger', 'A tall wide man for the long ball.', '{7,11}', 334, 'win the long ball out wide', 81);

-- the links: what a role also is, beyond its one parent
SELECT pg_temp.link('r_false9', 'r_the10', 'plays_like', 'starts as the 9, plays as the 10');
SELECT pg_temp.link('r_false9', 'r_the9', 'defined_against', 'the 9 who is not a 9');
SELECT pg_temp.link('r_inside_forward', 'r_the9', 'plays_like', 'comes off the wing to score like a 9');
SELECT pg_temp.link('r_inside_forward', 'r_inverted_winger', 'overlaps', 'both cut inside — one to score, one to create');
SELECT pg_temp.link('r_wide_playmaker', 'r_the10', 'plays_like', 'comes inside to create');
SELECT pg_temp.link('r_shadow_striker', 'r_second_striker', 'overlaps', '');
SELECT pg_temp.link('r_trequartista', 'r_trequartista_fwd', 'same_name', 'one from the 10, one from the front line');
SELECT pg_temp.link('r_deep_lying_forward', 'r_false9', 'overlaps', 'both come short — one links, one makes the extra man');
SELECT pg_temp.link('r_complete_forward', 'r_target_man', 'overlaps', '');
SELECT pg_temp.link('r_complete_forward', 'r_advanced_forward', 'overlaps', '');
SELECT pg_temp.link('r_raumdeuter', 'r_second_striker', 'plays_like', 'finds the space a 9½ finds');
SELECT pg_temp.link('r_inverted_fb', 'r_pivot', 'plays_like', 'steps into midfield beside the 6');
SELECT pg_temp.link('r_inverted_wing_back', 'r_inverted_fb', 'overlaps', '');
SELECT pg_temp.link('r_half_back', 'r_cb', 'plays_like', 'a centre-back in build-up');
SELECT pg_temp.link('r_regista', 'r_half_back', 'overlaps', 'both drop deep — one to dictate, one to make the three');
SELECT pg_temp.link('r_ball_winner', 'r_dm_ball_winner', 'same_name', 'one as an 8, one as a 6');
SELECT pg_temp.link('r_mezzala', 'r_box_to_box', 'overlaps', '');
SELECT pg_temp.link('r_wing_back', 'r_wide_mid', 'overlaps', 'the whole flank either way');
SELECT pg_temp.link('r_libero', 'r_sweeper_keeper', 'overlaps', 'both sweep behind the line');
SELECT pg_temp.link('r_segundo_volante', 'r_box_to_box', 'overlaps', '');
-- numbers by convention: the Argentine 5 is the holding midfielder (in England the 5 is a centre-back)
INSERT INTO game_class_tags (class_id, tag) SELECT id, 'ar:5' FROM game_classes WHERE code IN ('r_pivot', 'r_anchor', 'r_regista', 'r_half_back', 'r_dm_ball_winner') ON CONFLICT DO NOTHING;
COMMIT;
