-- 5057 (2026-11-28): ROLE — each player's own decision of what he is in the play (owner 11/28: "i hate 'what is his
-- job right now?' … take all concepts and list how many are exclusive … is that a machine right there?" · "there needs
-- to be a state machine for each player to decide what they are 1st, 2nd etc" · "2 guys may think they are 1st lol and
-- that is feature not bug"). The principles of play: 1st / 2nd / 3rd defender and attacker, + recovering + keeper —
-- one machine for every phase. The machines that are the HOW of a role move inside that role's state. The engine's
-- job machine stays (it is what moves him today) under a plain name until Role takes over from it.
BEGIN;
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order)
VALUES ('role', 'Role', 'player', NULL, NULL, 'design',
        'What he is in the play right now, decided by EACH player from his own read — nearest in time to the ball, goal-side, a mate''s call. Two can both think they are the 1st defender, or nobody goes: that is real football, not a bug. One at a time; every phase.', 6);
INSERT INTO game_machine_states (machine_id, code, title, status, sort_order)
SELECT id, v.code, v.title, 'design', v.so FROM game_machines, (VALUES
  ('first_defender', '1st defender — on the ball', 1), ('second_defender', '2nd defender — covering the 1st', 2),
  ('third_defender', '3rd defender — balance away from the ball', 3), ('recovering', 'Recovering — getting back goal-side', 4),
  ('first_attacker', '1st attacker — on the ball', 5), ('second_attacker', '2nd attacker — support near the ball', 6),
  ('third_attacker', '3rd attacker — width, depth, runs', 7), ('keeper', 'Keeper', 8)) v(code, title, so)
 WHERE game_machines.code = 'role';
INSERT INTO game_machine_transitions (machine_id, from_state_id, to_state_id, label, status, sort_order)
SELECT m.id, NULL, s.id, v.label, 'design', s.sort_order FROM game_machines m JOIN game_machine_states s ON s.machine_id = m.id
  JOIN (VALUES
   ('first_defender', 'when their man has the ball and HE reads he gets to him first (nearest in time, goal-side) — or a mate calls "you go!"'),
   ('second_defender', 'when a mate is the 1st defender and he is the nearest who can cover that mate''s back, goal-side of the ball'),
   ('third_defender', 'when they have the ball and someone else is 1st and 2nd — he gives balance: his man, his zone, the far side'),
   ('recovering', 'when they have the ball and he is on the wrong side of it (nearer their goal than the ball): back goal-side first'),
   ('first_attacker', 'when he has the ball'),
   ('second_attacker', 'when a mate has the ball and he is near enough to give him a pass (about 20 m)'),
   ('third_attacker', 'when a mate has the ball and he is further away: width, depth, a run'),
   ('keeper', 'when he is the goalkeeper')) v(code, label) ON v.code = s.code
 WHERE m.code = 'role';
-- the HOW of each role moves inside its state (page structure; the engine is unchanged)
UPDATE game_machines c SET parent_state_id = (SELECT s.id FROM game_machine_states s JOIN game_machines r ON r.id = s.machine_id
                                               WHERE r.code = 'role' AND s.code = v.st)
  FROM (VALUES ('press-phases', 'first_defender'), ('engine-press', 'first_defender'), ('duel-ways', 'first_defender'),
               ('engine-loose_ball', 'first_defender'), ('intercept-ways', 'first_defender'),
               ('engine-cover', 'second_defender'), ('engine-double_team', 'second_defender'),
               ('engine-marking_scheme', 'third_defender'), ('marking-steps', 'third_defender'), ('box-defence', 'third_defender'),
               ('engine-recover', 'recovering'),
               ('decisions-on_ball', 'first_attacker'), ('support-ways', 'second_attacker'), ('receive-ways', 'second_attacker'),
               ('run-ways', 'third_attacker'), ('box-ways', 'third_attacker'), ('decisions-keeper', 'keeper')) v(code, st)
 WHERE c.code = v.code;
UPDATE game_machines SET title = 'Engine job (what moves him today — Role takes over from it)',
       note = 'The engine''s job state (ai/Players): one at a time, what actually moves him today. Being folded into Role — its states are the HOW inside each role.'
 WHERE code = 'player-job';
COMMIT;
-- (same day) its engine name, so gen_machines.py builds it into the engine
UPDATE game_machines SET engine_code = 'role' WHERE code = 'role';
