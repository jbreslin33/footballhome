-- 5043 (2026-11-28): the SHAPE machine — the default layer (owner 11/28: "wouldn't there be a we have ball state? …
-- can this hold the shape be all 4 phases? … its when a player just slots into the formation … on offense and
-- defense … not doing anything in particular? so can be over ridden?" · "do we need a machine for formation/shape").
-- "Holding the shape: hold or stand off?" (decisions-hold_block) becomes TOP LEVEL, always awake, lowest priority:
-- which of the team's shapes he is in (or moving between) and his spot in it; any other machine that wants him
-- overrides it. Its states follow his own possession read. The shape boxes (ours / rest defence / block / back line /
-- set pieces) move inside its states. The formation itself (4-3-3 …) is plan data, not a state. DB + page only.
BEGIN;
UPDATE game_machines SET parent_state_id = NULL, moment = NULL, sort_order = 5,
       title = 'Shape: which shape is he in, and where is his spot?',
       note = 'The default layer: whenever nothing more particular wants him, he slots into his spot in the team''s shape — in every phase. Always awake, lowest priority: any other machine that wants him (press, mark, a run, the ball coming to him) overrides it until it lets go. The state follows his own read of whose ball it is; where exactly his spot is comes from the plan''s formation and the boxes inside each state.'
 WHERE code = 'decisions-hold_block';

-- the two engine states, renamed for what they are
UPDATE game_machine_states SET code = 'in_block', title = 'In the block (their ball): his spot in our defensive shape', sort_order = 2
 WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'decisions-hold_block') AND code = 'hold';
UPDATE game_machine_states SET code = 'their_restart', title = 'Their restart: back off the Laws'' distance, then his spot', sort_order = 6
 WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'decisions-hold_block') AND code = 'law_distance';
INSERT INTO game_machine_states (machine_id, code, title, status, sort_order)
SELECT m.id, v.code, v.title, v.status, v.so FROM game_machines m,
 (VALUES ('in_our_shape', 'In our shape (our ball): his spot in our in-possession shape', 'engine', 1),
         ('spreading',    'Just won it: spreading out into our shape', 'design', 3),
         ('getting_back', 'Just lost it: getting back into the block', 'design', 4),
         ('our_restart',  'Our restart: his set-piece spot', 'design', 5)) v(code, title, status, so)
 WHERE m.code = 'decisions-hold_block';

-- the shape boxes nest inside the states they serve
UPDATE game_machines SET parent_state_id = (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id
       WHERE m.code = 'decisions-hold_block' AND s.code = v.st)
  FROM (VALUES ('ip-shape', 'in_our_shape'), ('rest-defence', 'in_our_shape'), ('block-ways', 'in_block'), ('back-line', 'in_block'),
               ('set-ours', 'our_restart'), ('set-theirs', 'their_restart')) v(code, st)
 WHERE game_machines.code = v.code;

-- the job: "nothing particular" in any phase
UPDATE game_machine_states SET title = 'Nothing particular: the Shape machine places him (any phase)'
 WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'player-job') AND code = 'hold_block';

INSERT INTO game_machine_transitions (machine_id, from_state_id, to_state_id, label, status, sort_order)
SELECT m.id, NULL, NULL, v.label, v.status, v.so FROM game_machines m,
 (VALUES ('another machine wants him (press, mark, a run, the ball) → overridden until it lets go', 'engine', 2)) v(label, status, so)
 WHERE m.code = 'decisions-hold_block';
COMMIT;
