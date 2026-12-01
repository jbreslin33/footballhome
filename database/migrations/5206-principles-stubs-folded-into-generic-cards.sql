-- 5206: 📜 Principle stubs folded into the generic card they fit (owner 12/01: "lets look for patterns to merge and
-- basically 'add' ones that fit to the more generic card … true outliers of course leave them" · "we can handle
-- outliers and examine them").
--
-- The 11/26 federation sweep made a card for every phrase it did not recognise ("Named by fed-x … definition owed").
-- Each one's source entries move to the generic card it is a case of (relation kept, or 'overlaps' where it is only
-- part of the idea), its game-model / club-model / engine-principle references follow, and the stub card goes.
-- Also folded, small cards that are a case of a bigger one: Shift → Compactness, Help → Pressure (owner 11/29:
-- "Pressure can be two men"), Permuta → Cover (11/29: "CB sliding behind FB = inside cover"), Overlap and Diagonal run
-- → Mobility. Stubs that are real principles of their own keep their card and get a definition; true outliers stay.
BEGIN;

CREATE OR REPLACE FUNCTION pg_temp.fold_principle(from_code text, to_code text, force_rel text DEFAULT NULL, keep_from boolean DEFAULT false)
RETURNS void LANGUAGE plpgsql AS $$
DECLARE f int; t int;
BEGIN
  SELECT id INTO f FROM game_play_principles WHERE code = from_code;
  SELECT id INTO t FROM game_play_principles WHERE code = to_code;
  IF f IS NULL OR t IS NULL THEN RAISE EXCEPTION 'fold_principle: % → % (missing card)', from_code, to_code; END IF;

  INSERT INTO game_common_principle_links (term_id, principle_id, relation)
  SELECT l.term_id, t, COALESCE(force_rel, l.relation) FROM game_common_principle_links l WHERE l.principle_id = f
  ON CONFLICT (term_id, principle_id) DO UPDATE
    SET relation = CASE WHEN game_common_principle_links.relation = 'same' OR EXCLUDED.relation = 'same' THEN 'same'
                        WHEN game_common_principle_links.relation = 'part_of' OR EXCLUDED.relation = 'part_of' THEN 'part_of'
                        ELSE 'overlaps' END;
  INSERT INTO game_play_principle_sources (principle_id, source_id, note)
  SELECT t, source_id, note FROM game_play_principle_sources WHERE principle_id = f ON CONFLICT DO NOTHING;
  INSERT INTO game_model_principles (model_id, principle_id, moment, emphasis, own_words)
  SELECT model_id, t, moment, emphasis, own_words FROM game_model_principles WHERE principle_id = f
  ON CONFLICT (model_id, principle_id, moment) DO UPDATE
    SET emphasis = GREATEST(game_model_principles.emphasis, EXCLUDED.emphasis),
        own_words = CASE WHEN game_model_principles.own_words = '' THEN EXCLUDED.own_words
                         WHEN EXCLUDED.own_words = '' OR position(EXCLUDED.own_words IN game_model_principles.own_words) > 0 THEN game_model_principles.own_words
                         ELSE game_model_principles.own_words || ' · ' || EXCLUDED.own_words END;
  IF keep_from THEN RETURN; END IF;

  UPDATE club_game_model_principles SET play_principle_id = t WHERE play_principle_id = f;
  UPDATE game_principles SET play_principle_id = t WHERE play_principle_id = f;
  UPDATE game_play_principles SET parent_id = t WHERE parent_id = f;
  DELETE FROM game_model_principles WHERE principle_id = f;
  DELETE FROM game_common_principle_links WHERE principle_id = f;
  DELETE FROM game_play_principles WHERE id = f;
END $$;

-- ⚽ In possession
SELECT pg_temp.fold_principle('x-first-attacker', 'penetration', 'overlaps');          -- Norway: the first attacker's job (mirror of Pressure)
SELECT pg_temp.fold_principle('x-staggered-lines-no-duplicated-positions', 'support'); -- Moldova: angles, no two men in one line
SELECT pg_temp.fold_principle('x-optimal-distances-spacing', 'support');               -- Moldova: distances between men
SELECT pg_temp.fold_principle('x-attacking-geometry-shape-triangles', 'support');      -- Poland: triangles
SELECT pg_temp.fold_principle('x-create-and-occupy-space', 'mobility');                -- Kazakhstan: move to make and take space
SELECT pg_temp.fold_principle('overlap', 'mobility');                                  -- a run round the outside
SELECT pg_temp.fold_principle('diagonal-run', 'mobility');                             -- a run across and forward
SELECT pg_temp.fold_principle('x-numbers-in-the-final-zone', 'numerical-superiority', 'overlaps');  -- Poland: more men high
SELECT pg_temp.fold_principle('x-ball-circulation-inside-outside', 'x-switch-play', 'overlaps');    -- USSF D: inside ↔ outside
-- ⚡ To attack
SELECT pg_temp.fold_principle('x-counter-attack-after-regain', 'x-counter-attack');    -- Kazakhstan: same idea
SELECT pg_temp.fold_principle('x-anticipate-transition', 'x-counter-attack', 'overlaps');  -- USSF D: be ready to break before we win it
SELECT pg_temp.fold_principle('x-proactive-take-the-game-to-the-opponent', 'x-take-the-initiative');  -- Brazil: ser propositivo
-- Both
SELECT pg_temp.fold_principle('x-total-involvement', 'defensive-unity', NULL, true);   -- USSF D "all attack, all defend": both halves
SELECT pg_temp.fold_principle('x-total-involvement', 'offensive-unity');
SELECT pg_temp.fold_principle('x-moment-attacking-organisation', 'x-four-phases-of-the-game');
SELECT pg_temp.fold_principle('x-moment-attacking-transition', 'x-four-phases-of-the-game');
SELECT pg_temp.fold_principle('x-moment-defensive-organisation', 'x-four-phases-of-the-game');
-- 🛡 Out of possession / 🔁 to defend
SELECT pg_temp.fold_principle('x-recovery-run-recover-shape', 'delay');                -- USSF D: can't win it at once → recover into shape
SELECT pg_temp.fold_principle('x-steer-the-opponent-s-attack', 'pressure', 'part_of');            -- Kazakhstan, Tahiti: show them one way
SELECT pg_temp.fold_principle('x-gap-distance-to-the-opponent', 'pressure', 'part_of');           -- Moldova: the gap to the man on the ball
SELECT pg_temp.fold_principle('help', 'pressure', 'part_of');                                     -- the second man doubling on the ball
SELECT pg_temp.fold_principle('x-prevent-switch', 'balance');                          -- Wales: the far side guards the switch
SELECT pg_temp.fold_principle('permuta', 'cover');                                     -- the cover man's swap
SELECT pg_temp.fold_principle('shift', 'compactness');                                 -- the block slides with the ball
SELECT pg_temp.fold_principle('x-positioning-goal-side-placement', 'mark');            -- Moldova: goal-side of your man
SELECT pg_temp.fold_principle('x-don-t-cross-over-keep-zonal-order', 'keep-organisation');  -- Moldova: keep the zonal order

-- Other names on the generic cards (the folded words that are not already a 'same' source term)
UPDATE game_play_principles SET aka = aka || '; first attacker'                                   WHERE code = 'penetration';
UPDATE game_play_principles SET aka = aka || '; spacing; staggered lines; triangles'              WHERE code = 'support';
UPDATE game_play_principles SET aka = 'movement; create and occupy space; overlap; diagonal run; third-man run' WHERE code = 'mobility';
UPDATE game_play_principles SET aka = 'numbers up; more of us at the ball; numbers in the final zone' WHERE code = 'numerical-superiority';
UPDATE game_play_principles SET aka = 'the first defender''s delay; the first defender; contención; show him one way; steer their attack; the gap; help; double on the ball' WHERE code = 'pressure';
UPDATE game_play_principles SET aka = aka || '; prevent the switch'                               WHERE code = 'balance';
UPDATE game_play_principles SET aka = aka || '; permuta; the swap'                                WHERE code = 'cover';
UPDATE game_play_principles SET aka = 'concentration; shift; slide across; basculación'           WHERE code = 'compactness';
UPDATE game_play_principles SET aka = 'marking; goal-side of your man'                            WHERE code = 'mark';
UPDATE game_play_principles SET aka = aka || '; don''t cross over; keep the zonal order'          WHERE code = 'keep-organisation';
UPDATE game_play_principles SET aka = aka || '; everyone attacks; total involvement'              WHERE code = 'offensive-unity';
UPDATE game_play_principles SET aka = aka || '; everyone defends; total involvement'              WHERE code = 'defensive-unity';

-- Definitions where the folded case adds to the generic one
UPDATE game_play_principles
   SET definition = 'The nearest man to the ball goes to it, goal side, to stop it going forward and win it when he can. Ways to pressure: close the gap to the right distance; steer him — show him one way, away from goal, toward the touchline or into a trap; a second man doubles on the ball (help).'
 WHERE code = 'pressure';
UPDATE game_play_principles
   SET definition = 'The team narrows and shortens around the ball and toward our goal, so the space between and behind the lines is small and every pass through it is hard; when the ball moves across, the whole block slides with it (shift).'
 WHERE code = 'compactness';

-- Stubs that are principles of their own: a name and a definition
UPDATE game_play_principles SET title = 'Counter-attack', aka = 'counter; break; fast break; kontring; serangan balik; counter-attack after regain',
       definition = 'The moment we win it, go forward fast — first look forward, few touches, runners past the ball — and score before they are back in shape. Ready before it happens: men who expect the regain are already set to break.',
       is_not = 'Not slow build-up after a regain (that is Keep the ball); not Immediate regain (that is winning it back after we lose it).'
 WHERE code = 'x-counter-attack';
UPDATE game_play_principles SET title = 'Switch play', aka = 'switch the ball; change the point of attack; spelvändning; ball circulation inside-outside',
       definition = 'Move the ball from the crowded side to the open one — across the back, through the middle or one long pass — before their block can slide across, so the attack restarts where they are thin.',
       is_not = 'Not Width (standing wide); the switch uses the width.'
 WHERE code = 'x-switch-play';
UPDATE game_play_principles SET title = 'Rest defence', aka = 'restforsvar; attack with six, enough left to recover; defend while attacking',
       definition = 'While we attack, the men behind the ball stand where a lost ball can be stopped at once — on their forwards, in front of the counter, with numbers to spare — so losing it does not mean a counter-attack against us.',
       is_not = 'Not Delay or Immediate regain (what we do after losing it); rest defence is set before we lose it.'
 WHERE code = 'x-rest-defence';
UPDATE game_play_principles SET title = 'Take the initiative', aka = 'be proactive; ser propositivo; ter iniciativa; prendre des initiatives; take the game to them',
       definition = 'Make the game happen rather than wait for it: with the ball, choose to go and hurt them; without it, go and win it rather than sit and hope.'
 WHERE code = 'x-take-the-initiative';
-- Outliers kept as they are, definitions written so nothing reads "owed"; owner to examine
UPDATE game_play_principles SET title = 'The four moments', aka = 'four phases of the game; attacking organisation; defensive organisation; attacking transition; defensive transition',
       definition = 'The game is always in one of four moments — we have it, they have it, we just won it, we just lost it — and each asks different things. (This is how the page is split, the moment pills.)'
 WHERE code = 'x-four-phases-of-the-game';
UPDATE game_play_principles SET title = 'Excellence', definition = 'Brazil''s youth identity: value doing things well, every time.' WHERE code = 'x-excellence';
UPDATE game_play_principles SET title = 'Consistency', definition = 'Brazil''s youth identity: play to the same level match after match.' WHERE code = 'x-consistency';

DO $$ BEGIN
  IF EXISTS (SELECT 1 FROM game_play_principles WHERE definition LIKE '%definition owed%') THEN
    RAISE EXCEPTION 'a principle still reads "definition owed"'; END IF;
END $$;
COMMIT;
