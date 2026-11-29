-- 5111: "Offside line: where is he?" — the attacker's read of the line (owner 11/28: "firmino looks unaware of offside
-- line. do we need a state machine for that?" · "like i know im off or i need to run this way to be on?" · "or is it a
-- class? an instance connected to player? like a concept?"). All three, one each: the CONCEPT is card #184 Stay onside
-- (hung under these states); how good he is at it is his CLASS (his knowledge of #184, his ratings, his position's
-- methods); this MACHINE is what his instance is doing about it right now. The line itself = their second-last man,
-- live (Possession::offsideLine). The only way back onside is toward our goal (or their line dropping).
BEGIN;
INSERT INTO game_machines (code, title, scope, moment, status, engine_code, note, sort_order)
VALUES ('offside-read', 'Offside line: where is he?', 'player', 'in_possession', 'engine', 'offside_read',
        'Our ball, a man not on it: how he stands to their offside line (their second-last man). Back toward our goal is the only way onside.', 212);
INSERT INTO game_machine_states (machine_id, code, title, status, engine_code, sort_order)
SELECT m.id, v.code, v.title, 'engine', 'offside_read.' || v.code, v.o
  FROM game_machines m, (VALUES
    ('clear',    'Onside — clear of the line', 1),
    ('shoulder', 'On the shoulder — level, ready to go', 2),
    ('back',     'I know I''m off — getting back onside', 3),
    ('out',      'I know I''m off — staying out of it', 4),
    ('timing',   'Timing the run — onside, going as it''s played', 5)) v(code, title, o)
 WHERE m.code = 'offside-read';
INSERT INTO game_machine_state_concepts (state_id, concept_id, sort_order)
SELECT s.id, 184, 1 FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'offside-read';
COMMIT;
