-- 5374: ⚖️ Law 2 — The Ball (owner 12/04 "go law 2"; logical order, no shortcuts). Second Law of layer 1 on the 🗺 Map.
-- The ball's size and mass were physics settings (physics.ball.diameter_m / mass_kg, mig 821) and its radius a separate
-- hard-coded 0.109 m in core/Ball.hpp. Now core::MatchBall (game/src/core/MatchBall.hpp) is built from these rows
-- ("law.2.<code>"): BallFlight's drag reads its diameter and mass, the World its radius (Law 9 out / goal: the whole ball).
-- Ours is the ball Goff & Carré measured (2009): 0.218 m across = 68.5 cm round, 0.424 kg — inside the Law.
-- Checked 12/04 against https://www.theifab.com/laws/latest/the-ball/ (Law 2.1-2.3).
-- value NULL = a range the Law sets that we do not model (pressure: the bounce is grass + ball together, kBallRestitution).
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (2, 2, 'law-2-the-ball', 'The Ball',
        'Spherical, of suitable material, 68-70 cm round, 410-450 g at the start, 0.6-1.1 atm at sea level; a defective ball stops play (dropped ball, or the restart retaken); changed only with the referee''s permission.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (2, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 2 The Ball (2.1-2.3), https://www.theifab.com/laws/latest/the-ball/ — read 12/04', true);

ALTER TABLE game_law_measures ALTER COLUMN value DROP NOT NULL;
COMMENT ON COLUMN game_law_measures.value IS 'The number we play with; NULL = the Law sets a range we do not model (the engine skips it).';

INSERT INTO game_law_measures (law_id, code, title, what, value, unit, law_min, law_max, in_engine, sort_order) VALUES
 (2, 'diameter_m', 'Size', 'Circumference 68-70 cm (21.6-22.3 cm across). Ours 0.218 m across = 68.5 cm round (Goff & Carré 2009).', 0.218, 'm', 0.2165, 0.2228, true, 1),
 (2, 'mass_kg', 'Weight', '410-450 g at the start of the match. Ours 0.424 kg (Goff & Carré 2009).', 0.424, 'kg', 0.41, 0.45, true, 2),
 (2, 'pressure_atm', 'Pressure', '0.6-1.1 atmosphere (600-1,100 g/cm²) at sea level. Not modelled: the bounce keeps 55 % of its speed off grass (kBallRestitution), ball and turf together.', NULL, 'atm', 0.6, 1.1, false, 3);

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (18, 2, 'ball-defective', 'Defective ball', 'The ball bursts or goes out of shape in play → stop, change it, dropped ball where it was (to the side that had it or would have).', 'referee', 'teaching', 1),
 (19, 2, 'ball-defective-restart', 'Defective at a restart', 'Defective at a kick-off, goal kick, corner, free kick, penalty or throw-in → the restart is retaken; a penalty that bursts going forward before touching anyone or the frame → retaken.', 'referee', 'teaching', 2),
 (20, 2, 'ball-changed', 'Changing the ball', 'A ball changed during the match without the referee''s permission → not allowed; extra balls round the field only at his say.', 'referee', 'teaching', 3);

-- the ball's size and mass now live as Law 2's measures (core::MatchBall); the old physics rows go
DELETE FROM game_model_params WHERE owner = 'physics' AND code = 'ball' AND param IN ('diameter_m', 'mass_kg');

UPDATE game_taxonomy_categories
   SET holds = 'game_ref_laws (the referee''s Laws) · game_law_measures (every number a Law sets; core::Pitch reads Law 1, core::MatchBall Law 2) · physics settings',
       gap = 'Laws 3, 4, 7, 8, 10 not listed; zones and physics not rows; lines zero-width in the engine; ball pressure not modelled'
 WHERE code = 'laws';
COMMIT;
