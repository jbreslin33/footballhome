-- 5308: 📜 Principles un-folded: a card merges only when it is truly the same idea (owner 12/03: "if a principle is
-- truly the same combine if not leave naturally separate" · "if some one off fed has a principle that a concept(s)
-- in a game model link to so be it as it does not change the game but it does give a signature" · "sometimes our
-- taxonomy is just a link lol right? we don't judge").
--
-- Principles are not executed — concepts implement them — so a game model's links across the cards are its style
-- signature. Folding a distinct idea into a generic card (mig 5206, 12/01) lost that resolution. The 19 folded
-- cards that were a WAY of a card or a different idea come back with their own id, source terms, game-model and
-- club-model rows and moments (read from the 12/01 03:00 backup, taken after mig 5193 and before mig 5206); each now
-- has a definition and sits under its natural parent. The copies the fold made on the generic cards are removed, so
-- the same source term is not counted twice.
-- Stay merged (same idea in other words): counter-attack after regain = Counter-attack; proactive = Take the
-- initiative; the three moment cards = The four moments; total involvement = Offensive/Defensive unity. Also kept as
-- the owner judged them: Spread out / Superiority parents gone (5191/5192), Progress = Penetration (5193), Control
-- and restraint = Delay (5201).
BEGIN;

CREATE TEMP TABLE unfold (id int, code text, side text, title text, aka text, definition text, is_not text,
                          sort_order smallint, parent text, folded_into text) ON COMMIT DROP;
INSERT INTO unfold VALUES
 -- 🛡 ways to Pressure
 (27, 'help', 'defend', 'Help', 'ayudas; double on the ball; double team',
  'A team-mate comes in to double on the ball when the first defender needs it, so two men take the carrier.',
  'Not Cover (the second man stays behind, ready); Help goes to the ball.', 27, 'pressure', 'pressure'),
 (66, 'x-steer-the-opponent-s-attack', 'defend', 'Steer their attack', 'show him one way; orienter sur le côté; direct the attack',
  'The man pressing angles his run and body to show the carrier one way — down the line, away from goal, onto our strong side or into a trap — so their attack goes where we want it.',
  '', 90, 'pressure', 'pressure'),
 (61, 'x-gap-distance-to-the-opponent', 'defend', 'The gap', 'distance to the man on the ball; pressing distance',
  'The presser closes to the right distance: near enough that the carrier cannot play or turn freely, far enough that one touch does not beat him. The nearer our goal, the smaller the gap.',
  '', 90, 'pressure', 'pressure'),
 -- 🛡 Cover, Compactness, Balance, Mark, organisation
 (25, 'permuta', 'defend', 'Permuta (the swap)', 'rotation; the swap',
  'When the cover man steps out to the ball, a team-mate fills the place he left.', '', 25, 'cover', 'cover'),
 (26, 'shift', 'defend', 'Shift', 'basculación; sliding; slide across',
  'The whole block slides across with the ball, so the side the ball is on stays crowded.', '', 26, 'compactness', 'compactness'),
 (49, 'x-prevent-switch', 'defend', 'Prevent the switch', 'prevent and defend the switch',
  'Stop the ball reaching the far side: the presser''s angle and the far-side defenders shut the long switch, and if it comes, a man is there to meet it.',
  '', 90, 'balance', 'balance'),
 (64, 'x-positioning-goal-side-placement', 'defend', 'Goal-side positioning', 'goal-side of your man; placement',
  'Each defender places himself goal-side — between his man, the ball and our goal — before anything else.',
  '', 90, 'mark', 'mark'),
 (60, 'x-don-t-cross-over-keep-zonal-order', 'defend', 'Don''t cross over', 'keep the zonal order',
  'Defenders keep their zonal order: they do not cross paths behind each other to follow runners; they pass the runner on.',
  '', 90, 'keep-organisation', 'keep-organisation'),
 -- 🔁 transition
 (51, 'x-recovery-run-recover-shape', 'defend', 'Recovery run', 'recover shape; recover with speed; recover when pressure is broken',
  'When we cannot win it straight back, the men caught upfield or beaten sprint back goal-side — inside the ball, toward our goal — and rebuild our shape before they can use the space.',
  'Not Delay (slowing the man on the ball); recovery is the run of the men behind it.', 90, NULL, 'delay'),
 (37, 'x-anticipate-transition', 'both', 'Anticipate the transition', 'anticipate regaining the ball; anticipate the counter; take countermeasures',
  'Read the change of possession before it happens: when we are about to win it, men already move to attacking spots; when we are about to lose it, men already move to stop the counter.',
  'Not Counter-attack or Immediate regain themselves; this is the step before them.', 90, NULL, 'x-counter-attack'),
 -- ⚽ in possession
 (44, 'x-first-attacker', 'attack', 'First attacker', 'the first attacker and the rest of us',
  'The man on the ball is the first attacker: he looks to go forward — shoot, pass forward, carry — and the rest play off his decision.',
  '', 90, 'penetration', 'penetration'),
 (65, 'x-staggered-lines-no-duplicated-positions', 'attack', 'Staggered lines', 'no duplicated positions; broken lines in attack',
  'No two team-mates stand in the same line across or up the pitch, so each pass has an angle and one defender cannot cut out two options.',
  '', 90, 'support', 'support'),
 (63, 'x-optimal-distances-spacing', 'attack', 'Optimal distances', 'spacing',
  'Team-mates keep the right distances in the system — near enough to pass and support, far enough to stretch them and not crowd one space.',
  '', 90, 'support', 'support'),
 (57, 'x-attacking-geometry-shape-triangles', 'attack', 'Triangles', 'attacking geometry; diamonds',
  'Attacking shape built from triangles and diamonds round the ball, so the man on it always has two passing angles.',
  '', 90, 'support', 'support'),
 (59, 'x-create-and-occupy-space', 'attack', 'Create and occupy space', 'play between the lines; the intervals',
  'One man moves to open a space and a team-mate (or he himself) arrives in it at the right moment — between the lines, in the gaps.',
  '', 90, 'mobility', 'mobility'),
 (23, 'overlap', 'attack', 'Overlap', '',
  'A team-mate runs round the outside of the man on the ball to give him a pass or pull a defender.', '', 23, 'mobility', 'mobility'),
 (24, 'diagonal-run', 'attack', 'Diagonal run', '',
  'A run across and forward, hard for a back line to pass on.', '', 24, 'mobility', 'mobility'),
 (62, 'x-numbers-in-the-final-zone', 'attack', 'Numbers in the final zone', 'more men high',
  'Get many men into the zone near their goal: the more attackers high up, the more chances to score.',
  '', 90, 'numerical-superiority', 'numerical-superiority'),
 (39, 'x-ball-circulation-inside-outside', 'attack', 'Inside–outside circulation', 'flow of the ball inside to outside and back',
  'Move the ball from the middle to the flank and back again, so their block has to shift in and out and a gap opens.',
  'Not Switch play (side to side); this is in and out.', 90, 'x-switch-play', 'x-switch-play');

-- the cards
INSERT INTO game_play_principles (id, code, side, title, aka, definition, is_not, sort_order, level, parent_id)
SELECT u.id, u.code, u.side, u.title, u.aka, u.definition, u.is_not, u.sort_order, 'sub', p.id
  FROM unfold u LEFT JOIN game_play_principles p ON p.code = u.parent;
DO $$ BEGIN
  IF (SELECT count(*) FROM unfold u WHERE u.parent IS NOT NULL
        AND NOT EXISTS (SELECT 1 FROM game_play_principles p WHERE p.code = u.parent)) > 0 THEN
    RAISE EXCEPTION 'unfold: a parent card is missing'; END IF;
END $$;
SELECT setval('game_play_principles_id_seq', (SELECT max(id) FROM game_play_principles));

-- their source terms (as they were linked on 12/01 before the fold)
CREATE TEMP TABLE unfold_terms (term_id int, card_id int, relation text) ON COMMIT DROP;
INSERT INTO unfold_terms VALUES
 (70,27,'same'),(332,27,'overlaps'),(366,27,'overlaps'),
 (397,66,'same'),(428,66,'same'),
 (355,61,'same'),
 (69,25,'same'),
 (71,26,'same'),(199,26,'overlaps'),(340,26,'same'),
 (143,49,'same'),
 (356,64,'same'),
 (359,60,'same'),
 (239,51,'same'),
 (249,37,'same'),
 (177,44,'same'),
 (349,65,'same'),
 (348,63,'same'),
 (333,57,'same'),
 (388,59,'same'),(421,59,'overlaps'),
 (26,23,'same'),(166,23,'same'),(202,23,'same'),
 (27,24,'same'),
 (326,62,'same'),
 (255,39,'same');
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT term_id, card_id, relation FROM unfold_terms;
-- the copies on the generic card go (term 239 was on Delay before the fold too: it stays there as well)
DELETE FROM game_common_principle_links l
 USING unfold_terms t, unfold u, game_play_principles g
 WHERE u.id = t.card_id AND g.code = u.folded_into AND l.term_id = t.term_id AND l.principle_id = g.id
   AND NOT (t.term_id = 239 AND g.code = 'delay');

-- game-model rows (12/01 values) back on the card; the fold's copies on the generic card go, except Shift on
-- Compactness for models 53 and 103, which Compactness had before the fold
CREATE TEMP TABLE unfold_models (model_id int, card_id int, moment text, emphasis smallint, own_words text) ON COMMIT DROP;
INSERT INTO unfold_models VALUES
 (53,25,'in_possession',2,''),(58,25,'in_possession',2,''),(60,25,'in_possession',2,''),
 (53,26,'out_of_possession',2,''),(78,26,'out_of_possession',2,''),(82,26,'out_of_possession',3,''),(103,26,'out_of_possession',2,''),
 (39,51,'out_of_possession',3,'Recover When Pressure is Broken'),(39,51,'to_defend',3,'Recover with Speed'),
 (38,51,'out_of_possession',3,'Recover When Pressure is Broken'),(38,51,'to_defend',3,'Recover with Speed'),
 (46,51,'to_defend',3,''),(52,51,'to_defend',3,''),(84,51,'to_defend',2,''),(94,51,'to_defend',2,''),(96,51,'to_defend',2,''),
 (99,51,'to_defend',2,''),(101,51,'to_defend',2,''),(102,51,'to_defend',2,''),(103,51,'to_defend',2,''),(104,51,'to_defend',2,''),
 (39,37,'out_of_possession',3,'Take Countermeasures: Anticipate to Counter'),(39,37,'to_defend',3,'Take Countermeasures: Anticipate the Counter'),
 (38,37,'out_of_possession',3,'Take Countermeasures: Anticipate to Counter'),(38,37,'to_defend',3,'Take Countermeasures: Anticipate the Counter'),
 (95,37,'to_defend',3,''),
 (65,23,'in_possession',2,''),(93,23,'in_possession',2,'');
INSERT INTO game_model_principles (model_id, principle_id, moment, emphasis, own_words)
SELECT model_id, card_id, moment, emphasis, own_words FROM unfold_models;
DELETE FROM game_model_principles m
 USING unfold_models x, unfold u, game_play_principles g
 WHERE u.id = x.card_id AND g.code = u.folded_into
   AND m.model_id = x.model_id AND m.principle_id = g.id AND m.moment = x.moment
   AND NOT (g.code = 'compactness' AND x.model_id IN (53, 103));

-- our club model's rows that named them
UPDATE club_game_model_principles SET play_principle_id = 51 WHERE id IN (3015, 3031);
UPDATE club_game_model_principles SET play_principle_id = 37 WHERE id IN (3016, 3032);

-- moments (12/01)
INSERT INTO game_play_principle_moments (principle_id, moment) VALUES
 (27,'out_of_possession'),(66,'out_of_possession'),(61,'out_of_possession'),(25,'out_of_possession'),(26,'out_of_possession'),
 (49,'out_of_possession'),(64,'out_of_possession'),(60,'out_of_possession'),(51,'to_defend'),(37,'to_defend'),(37,'to_attack'),
 (44,'in_possession'),(65,'in_possession'),(63,'in_possession'),(57,'in_possession'),(59,'in_possession'),(23,'in_possession'),
 (24,'in_possession'),(62,'in_possession'),(39,'in_possession');

-- the generic cards: the restored names come off their other names (they are cards again)
UPDATE game_play_principles SET aka = 'going forward; progress; play forward; break the line; progresar; progresser' WHERE code = 'penetration';
UPDATE game_play_principles SET aka = 'support behind the ball; cobertura ofensiva' WHERE code = 'support';
UPDATE game_play_principles SET aka = 'movement; third-man run' WHERE code = 'mobility';
UPDATE game_play_principles SET aka = 'numbers up; more of us at the ball' WHERE code = 'numerical-superiority';
UPDATE game_play_principles SET aka = 'the first defender''s delay; the first defender; contención' WHERE code = 'pressure';
UPDATE game_play_principles SET aka = 'the third defenders' WHERE code = 'balance';
UPDATE game_play_principles SET aka = 'depth; the second defender; cobertura' WHERE code = 'cover';
UPDATE game_play_principles SET aka = 'concentration; close the passing lanes; deny the key pass; defend against breaking lines' WHERE code = 'compactness';
UPDATE game_play_principles SET aka = 'marking' WHERE code = 'mark';
UPDATE game_play_principles SET aka = 'estabilidade da organização; order' WHERE code = 'keep-organisation';
UPDATE game_play_principles SET aka = 'switch the ball; change the point of attack; spelvändning' WHERE code = 'x-switch-play';
UPDATE game_play_principles
   SET definition = 'The moment we win it, go forward fast — first look forward, few touches, runners past the ball — and score before they are back in shape.'
 WHERE code = 'x-counter-attack';

DO $$ BEGIN
  IF (SELECT count(*) FROM game_play_principles) <> 56 THEN
    RAISE EXCEPTION 'unfold: expected 56 cards, got %', (SELECT count(*) FROM game_play_principles); END IF;
  IF EXISTS (SELECT 1 FROM game_play_principles WHERE definition LIKE '%definition owed%') THEN
    RAISE EXCEPTION 'a principle still reads "definition owed"'; END IF;
  IF EXISTS (SELECT 1 FROM unfold u WHERE NOT EXISTS (SELECT 1 FROM game_common_principle_links l WHERE l.principle_id = u.id)) THEN
    RAISE EXCEPTION 'unfold: a restored card has no source term'; END IF;
END $$;
COMMIT;
