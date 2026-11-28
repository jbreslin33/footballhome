-- 5059 (2026-11-28): out of possession cleaned by the rule (docs/out-of-possession-sort.md; owner: "do your suggestion"):
-- a state is something one player IS; an arrow is a reason he CHANGES. (1) the 7 switch-reasons become arrows on Role /
-- press trigger / line; (2) the 5 two-player patterns become arrows into 2nd defender; (3) the 4 double-placed concepts
-- get one home; (4) the exact duplicate "Pressing the man on the ball" (same engine machine as "Press: approach or
-- arrival?") goes, and each duplicated card keeps one home. Page structure; engine unchanged except one unbuilt state.
BEGIN;
CREATE TEMP TABLE st ON COMMIT DROP AS
SELECT m.code mc, s.code sc, s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id;
CREATE TEMP TABLE mc ON COMMIT DROP AS SELECT code, id FROM game_machines;

-- (1) switch-reasons: off the engine job machine, onto the machine whose state they change
DELETE FROM game_machine_transitions WHERE concept_id IN (273, 274, 179, 105, 106, 178, 249, 48, 279, 243)
   AND machine_id = (SELECT id FROM mc WHERE code = 'player-job');
INSERT INTO game_machine_transitions (machine_id, from_state_id, to_state_id, concept_id, label, status, sort_order)
SELECT (SELECT id FROM mc WHERE code = v.m),
       (SELECT id FROM st WHERE mc = v.m AND sc = v.f), (SELECT id FROM st WHERE mc = v.m AND sc = v.t),
       v.cid, v.label, 'design', v.so
  FROM (VALUES
   ('role', 'third_defender', 'first_defender', 273, 'their man receives and he is the free man — he jumps, the markers stay', 20),
   ('role', 'third_defender', 'first_defender', 179, 'a bad touch near him — he goes', 21),
   ('role', 'first_defender', 'first_defender', 48, 'he passed it on — press the next man', 22),
   ('role', 'first_defender', 'first_defender', 249, 'beaten — turn and press again', 23),
   ('role', 'third_defender', 'third_defender', 274, 'blocked: the spare man and the screen hold their posts — he may not jump', 24),
   ('role', 'first_defender', 'recovering', 279, 'released (someone else has the carrier) — get back', 25),
   ('press-triggers', 'waiting', 'go', 106, 'a square pass — go', 10),
   ('press-triggers', 'waiting', 'go', 178, 'their keeper has it — hurry him (or drop)', 11),
   ('press-triggers', 'go', 'waiting', 243, 'the press is broken — drop and reset', 12),
   ('back-line', 'hold', 'step_up', 105, 'a back pass — the line steps up', 10)) v(m, f, t, cid, label, so);

-- (2) two-player patterns: arrows into 2nd defender (a mate is the 1st, so he becomes the 2nd)
DELETE FROM game_machine_state_concepts WHERE concept_id IN (117, 247, 260, 45, 46);
INSERT INTO game_machine_transitions (machine_id, from_state_id, to_state_id, concept_id, label, status, sort_order)
SELECT (SELECT id FROM mc WHERE code = 'role'), NULL, (SELECT id FROM st WHERE mc = 'role' AND sc = 'second_defender'), v.cid, v.label, 'design', v.so
  FROM (VALUES
   (117, 'a mate presses out wide — he covers him (one presses, one covers)', 30),
   (45, 'the carrier is near the touchline and a mate presses — he closes the trap', 31),
   (46, 'the carrier faces his own goal and a mate presses — he closes the trap', 32),
   (247, 'his wing-back jumps out — he, the outside centre-back, covers', 33),
   (260, 'the cover has stepped out — they swap jobs', 34)) v(cid, label, so);

-- (3) one home each
UPDATE game_machine_states SET concept_id = NULL WHERE id = (SELECT id FROM st WHERE mc = 'marking-steps' AND sc = 'contain');   -- 157 lives in the 1v1
UPDATE game_machine_states SET concept_id = NULL, title = 'Curved (on the cover shadow)'
 WHERE id = (SELECT id FROM st WHERE mc = 'press-approach' AND sc = 'curved');                                                   -- 27 lives in Angle
DELETE FROM game_machine_states WHERE id = (SELECT id FROM st WHERE mc = 'press-arrival' AND sc = 'with-the-ball');                -- 162 lives in marking
DELETE FROM game_engine_terms WHERE kind = 'machine_state' AND code = 'press_arrival.with_the_ball';
DELETE FROM game_machine_state_concepts WHERE concept_id = 17;
INSERT INTO game_machine_state_concepts (state_id, concept_id, sort_order) SELECT id, 17, 0 FROM st WHERE mc = 'role' AND sc = 'third_defender';

-- (4) the duplicate machine, and one home for each duplicated card
DELETE FROM game_machines WHERE code = 'engine-press';
UPDATE game_machine_states SET concept_id = NULL WHERE id IN (SELECT id FROM st WHERE mc = 'player-job' AND sc IN ('press_ball', 'chase_ball', 'cover', 'double_team', 'recover', 'mark_man'));
UPDATE game_machine_states SET concept_id = NULL WHERE id = (SELECT id FROM st WHERE mc = 'possession-read' AND sc = 'loose-5050');
DELETE FROM game_machine_state_concepts WHERE concept_id IN (1, 190, 131) AND state_id IN (SELECT id FROM st WHERE mc = 'off-ball');
INSERT INTO game_machine_state_concepts (state_id, concept_id, sort_order) SELECT id, 190, 0 FROM st WHERE mc = 'role' AND sc = 'first_defender';
COMMIT;
