-- 5120: WHAT HE SEES — a defender's situation as HE perceives it (docs/game-brains.md §5.2, build step 2; owner 11/29
-- "step 2 first"). His state is the situation he reads; Pressure / Cover / Balance / Recovery are what he does about it.
-- Awake while HIS possession read says they have the ball (settled or just won it). Two reads already exist and are
-- reused: "Is the ball open or closed?" and the moment (Possession).
-- His perception profile sets the distances (what "mine" and "near" mean to HIM). Today every man has the defaults
-- below (owner: "a players perception is unique to him" — per-player values come next). LABELS ONLY: Recognize.cpp,
-- not in the match hash or the harness; the game plays exactly as before.
BEGIN;
INSERT INTO game_machines (code, title, scope, moment, status, engine_code, note, sort_order) VALUES
 ('sees-ball',    'Their ball: where is it, from me?', 'player', 'out_of_possession', 'engine', 'sees_ball',
  'Nearest = the nearest of us and within what HE calls his (perception reach); near = a mate is nearer and he is within what he calls near; past me = the ball is nearer our goal than he is.', 90),
 ('sees-facing',  'Their ball: which way is the man on it facing?', 'player', 'out_of_possession', 'engine', 'sees_facing',
  'The carrier''s body: toward our goal, across, or toward his own goal.', 91),
 ('sees-zone',    'Their ball: where on the pitch is it?', 'player', 'out_of_possession', 'engine', 'sees_zone',
  'Thirds from our goal (35 m each); wide = outside the width of the penalty box.', 92),
 ('sees-numbers', 'Their ball: numbers around it?', 'player', 'out_of_possession', 'engine', 'sees_numbers',
  'Our outfield men v theirs within what he takes in around the ball.', 93),
 ('sees-man',     'Their ball: where''s my man?', 'player', 'out_of_possession', 'engine', 'sees_man',
  'His direct opponent: within what he calls tight, further, or he has none (the spare man).', 94),
 ('sees-space',   'Their ball: space behind us?', 'player', 'out_of_possession', 'engine', 'sees_space',
  'From our deepest outfield man to our goal line, against what he calls a lot.', 95);

INSERT INTO game_machine_states (machine_id, code, title, status, engine_code, sort_order)
SELECT m.id, v.code, v.title, 'engine', m.engine_code || '.' || v.code, v.o
  FROM game_machines m JOIN (VALUES
   ('sees-ball', 'nearest', 'Nearest — it''s mine', 1),
   ('sees-ball', 'near', 'Near — a mate is on it', 2),
   ('sees-ball', 'far', 'Far — not near me', 3),
   ('sees-ball', 'past', 'Past me — it''s behind me', 4),
   ('sees-facing', 'our_goal', 'Facing our goal', 1),
   ('sees-facing', 'across', 'Side-on, across', 2),
   ('sees-facing', 'own_goal', 'Facing his own goal', 3),
   ('sees-zone', 'our_third_central', 'Our third, central', 1),
   ('sees-zone', 'our_third_wide', 'Our third, wide', 2),
   ('sees-zone', 'middle_central', 'Middle third, central', 3),
   ('sees-zone', 'middle_wide', 'Middle third, wide', 4),
   ('sees-zone', 'their_third_central', 'Their third, central', 5),
   ('sees-zone', 'their_third_wide', 'Their third, wide', 6),
   ('sees-numbers', 'up', 'We''re up', 1),
   ('sees-numbers', 'even', 'Even', 2),
   ('sees-numbers', 'down', 'We''re down', 3),
   ('sees-man', 'tight', 'My man is tight to me', 1),
   ('sees-man', 'away', 'My man is away from me', 2),
   ('sees-man', 'none', 'No man — I''m spare', 3),
   ('sees-space', 'lots', 'Lots of space behind us', 1),
   ('sees-space', 'little', 'Little space behind us', 2)
  ) v(machine, code, title, o) ON v.machine = m.code;

-- his perception profile (defaults for every man until per-player values exist)
INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'perception', 'reach_m',   20, 'm', 'what a man calls "mine": nearest of us AND within this of the ball (mig 5120, labels; per-player next)'),
 ('physics', 'perception', 'near_m',    15, 'm', 'what a man calls "near" the ball (mig 5120)'),
 ('physics', 'perception', 'past_m',     2, 'm', 'the ball this much nearer our goal than him = past him (mig 5120)'),
 ('physics', 'perception', 'numbers_m', 15, 'm', 'how far round the ball he counts numbers (mig 5120)'),
 ('physics', 'perception', 'man_m',      5, 'm', 'his man within this = tight (mig 5120)'),
 ('physics', 'perception', 'space_m',   25, 'm', 'from our deepest outfield man to our goal line, more than this = lots of space behind (mig 5120)')
ON CONFLICT DO NOTHING;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Game HUD — what he sees', 'taxonomy', 'hud_sees', 'What he sees (their ball)', 953, true, false);
COMMIT;
