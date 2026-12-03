-- 5288: 📜 Merge/split review of all 56 principle cards (owner 12/03: "if a principle is truly the same combine if not
-- leave naturally separate" · "we do not have a bias to merge or separate right? just to find the truth" · "you can
-- change in db"). Every pair read for "same idea?", every card for "two ideas?", with the concept links (mig 5309)
-- as evidence. Five changes; everything else stays as it is.
--   Same → merged:
--     First attacker → Penetration. Penetration already says "the first question for the man on the ball", its
--       4 concepts are all Penetration's, and the mirror is filed the same way ("the first defender" is a name on
--       Pressure, not a card).
--     Triangles → Staggered lines. One geometry from two sides: never two men in one line is what makes the
--       triangles and diamonds; its one concept (No straight lines) is Staggered lines' too.
--   A second idea inside a card → its own child card:
--     Close the passing lanes, under Compactness (Denmark, Wales, Bielsa ×2; mig 5213 had filed it as a way of
--       Compactness inside that card's text — Shift, the other way written there, is already a child).
--     Partial libero (cover two), under Delay (Box Midfield p.26, Pivots p.31, Simeone p.254; owner 11/30 "even the
--       partial libero is under delay" — under it, now as its child; mig 5202 had folded it into the card).
--   Definition fix: Prevent the switch keeps the prevent half; meeting the switch once it comes is Balance.
BEGIN;

-- ── First attacker → Penetration ──
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT 177, id, 'same' FROM game_play_principles WHERE code = 'penetration'
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = 'same';
UPDATE game_play_principles SET aka = aka || '; first attacker; the first attacker and the rest of us' WHERE code = 'penetration';
DELETE FROM game_common_principle_links WHERE principle_id = 44;
DELETE FROM game_model_principles WHERE principle_id = 44;
UPDATE club_game_model_principles SET play_principle_id = (SELECT id FROM game_play_principles WHERE code = 'penetration') WHERE play_principle_id = 44;
UPDATE game_principles SET play_principle_id = (SELECT id FROM game_play_principles WHERE code = 'penetration') WHERE play_principle_id = 44;
DELETE FROM game_play_principles WHERE id = 44;   -- moments + concept links cascade (its concepts are all on Penetration)

-- ── Triangles → Staggered lines ──
INSERT INTO game_common_principle_links (term_id, principle_id, relation) VALUES (333, 65, 'same')
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = 'same';
INSERT INTO game_concept_principles (concept_id, principle_id, relation)
SELECT cp.concept_id, 65, cp.relation FROM game_concept_principles cp WHERE cp.principle_id = 57 ON CONFLICT DO NOTHING;
UPDATE game_play_principles
   SET title = 'Staggered lines (triangles)',
       aka = 'no duplicated positions; broken lines in attack; triangles; diamonds; attacking geometry',
       definition = 'No two team-mates stand in the same line across or up the pitch, so the shape round the ball is made of triangles and diamonds: every pass has an angle, the man on the ball always has two, and one defender cannot cut out two options.'
 WHERE id = 65;
DELETE FROM game_common_principle_links WHERE principle_id = 57;
DELETE FROM game_model_principles WHERE principle_id = 57;
DELETE FROM game_play_principles WHERE id = 57;

-- ── Close the passing lanes: child of Compactness ──
INSERT INTO game_play_principles (code, side, title, aka, definition, is_not, sort_order, level, parent_id)
SELECT 'close-the-passing-lanes', 'defend', 'Close the passing lanes', 'deny the key pass; defend against breaking lines; vi lukker boldbaner; prevent assists',
       'Stand in the lines their passes would travel through — between the ball and the men it could go to — so the key pass between or behind our lines is not on.',
       'Not Mark (staying on a man): the lane is shut wherever the man is.', 92, 'sub', id
  FROM game_play_principles WHERE code = 'compactness';
INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT id, 'out_of_possession' FROM game_play_principles WHERE code = 'close-the-passing-lanes';
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT v.term_id, p.id, v.rel FROM (VALUES (174, 'same'), (460, 'same'), (144, 'same'), (459, 'overlaps')) v(term_id, rel)
  CROSS JOIN game_play_principles p WHERE p.code = 'close-the-passing-lanes';
DELETE FROM game_common_principle_links
 WHERE term_id IN (144, 174, 459, 460) AND principle_id = (SELECT id FROM game_play_principles WHERE code = 'compactness');
INSERT INTO game_concept_principles (concept_id, principle_id, relation)
SELECT v.cid, p.id, v.rel FROM (VALUES (163, 'way_of'), (188, 'way_of'), (169, 'way_of'), (241, 'way_of'),
                                       (251, 'supports'), (191, 'supports'), (113, 'supports'), (165, 'supports')) v(cid, rel)
  CROSS JOIN game_play_principles p WHERE p.code = 'close-the-passing-lanes';
UPDATE game_play_principles SET aka = 'concentration' WHERE code = 'compactness';
UPDATE game_play_principles
   SET definition = 'The team narrows and shortens around the ball and toward our goal, so the space between and behind the lines is small and every pass through it is hard. Ways to be compact: shorten (the lines close up) and narrow (squeeze toward the ball); shift (the block slides across with the ball); close the passing lanes.'
 WHERE code = 'compactness';

-- ── Partial libero (cover two): child of Delay ──
INSERT INTO game_play_principles (code, side, title, aka, definition, is_not, sort_order, level, parent_id)
SELECT 'partial-libero', 'defend', 'Partial libero (cover two)',
       'cover two; sit between two; half free; balance player; Bielsa''s partial libero',
       'When a second attacker is more dangerous than your man, don''t stay glued to your man and let him through: partly free yourself, stand between the two, close enough to get back to your man while blocking the more dangerous one, until help arrives or we are one up.',
       'Not leaving your man free: you still cover him, and go back to him the moment the danger passes.', 92, 'sub', id
  FROM game_play_principles WHERE code = 'delay';
INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT p.id, m FROM game_play_principles p, unnest(ARRAY['out_of_possession', 'to_defend']) m WHERE p.code = 'partial-libero';
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT v.term_id, p.id, v.rel FROM (VALUES (490, 'same'), (491, 'same'), (492, 'overlaps')) v(term_id, rel)
  CROSS JOIN game_play_principles p WHERE p.code = 'partial-libero';
DELETE FROM game_common_principle_links
 WHERE term_id IN (490, 491, 492) AND principle_id = (SELECT id FROM game_play_principles WHERE code = 'delay');
INSERT INTO game_concept_principles (concept_id, principle_id, relation)
SELECT v.cid, p.id, v.rel FROM (VALUES (186, 'way_of'), (124, 'supports'), (133, 'supports'), (265, 'supports')) v(cid, rel)
  CROSS JOIN game_play_principles p WHERE p.code = 'partial-libero';
UPDATE game_play_principles
   SET aka = 'delay till help arrives; don''t press without the advantage; drop until we''re one up; control and restraint; patience; never accept being outnumbered; delay the counter; recover and reorganise',
       definition = 'Delay till help arrives. Without the advantage — outnumbered, often the moment we lose it — don''t press: stay on your feet, goal-side, slow them and keep them in front while team-mates get back, until help arrives and we are one up at the ball, or the ball gives us the edge (a bad touch, a back to goal, a slow or square pass). Then pressure. One man against two: the partial libero.'
 WHERE code = 'delay';

-- ── Prevent the switch: the prevent half only ──
UPDATE game_play_principles
   SET definition = 'Stop the ball reaching the far side: the presser''s angle and the far-side defenders shut the long switch before it is played.',
       is_not = 'Not Balance: meeting the switch once it has come is Balance.'
 WHERE code = 'x-prevent-switch';

DO $$ BEGIN
  IF (SELECT count(*) FROM game_play_principles) <> 56 THEN
    RAISE EXCEPTION 'review: expected 56 cards, got %', (SELECT count(*) FROM game_play_principles); END IF;
  IF EXISTS (SELECT 1 FROM game_concepts c WHERE NOT EXISTS
               (SELECT 1 FROM game_concept_principles l WHERE l.concept_id = c.id AND l.relation = 'way_of')) THEN
    RAISE EXCEPTION 'a concept lost its way_of link'; END IF;
END $$;
COMMIT;
