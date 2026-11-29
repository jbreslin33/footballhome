-- 5105: defending in LAYERS (owner 11/28: "its really pressure cover balance right? 1st 2nd and 3rd defenders?" · "you
-- could have 2 2nd defenders right one to right and 1 to left" · "and multiple 3rd defenders right?" · "for me its man on
-- ball man is 1st then on either side is 2nd then 1 more removed is 3rd etc").
--   Role: 1st = the man on the ball's man; on EACH side of him the nearest mate = a 2nd, the next = a 3rd, further = 4th+.
--   Each man still decides for himself — two 2nds (left and right), many 3rds, even two 1sts, by design.
--   New machine "Which side of the 1st?" (left / right), under the 2nd defender; the two loose out-of-possession
--   machines go under their layer (hiding a pass = the 1st's; close enough to his man = the 3rd's).
BEGIN;
UPDATE game_machine_states SET sort_order = sort_order + 1
 WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'role') AND sort_order >= 4;
INSERT INTO game_machine_states (machine_id, code, title, status, engine_code, sort_order)
SELECT id, 'further_defender', '4th+ defender — further removed', 'engine', 'role.further_defender', 4 FROM game_machines WHERE code = 'role';
UPDATE game_machine_states SET title = '1st defender — the man on the ball''s man (pressure)' WHERE engine_code = 'role.first_defender';
UPDATE game_machine_states SET title = '2nd defender — either side of the 1st (cover)' WHERE engine_code = 'role.second_defender';
UPDATE game_machine_states SET title = '3rd defender — one more removed (balance)' WHERE engine_code = 'role.third_defender';

INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, engine_code, note, sort_order)
SELECT 'cover-side', 'Which side of the 1st?', 'player', 'out_of_possession', s.id, 'engine', 'cover_side',
       'A 2nd (or 3rd, 4th…) defender is on the 1st''s left or right — as the team defends, facing up the pitch. Two 2nds = one each side.', 109
  FROM game_machine_states s WHERE s.engine_code = 'role.second_defender';
INSERT INTO game_machine_states (machine_id, code, title, status, engine_code, sort_order)
SELECT m.id, v.code, v.title, 'engine', 'cover_side.' || v.code, v.o
  FROM game_machines m, (VALUES ('left', 'On his left', 1), ('right', 'On his right', 2)) v(code, title, o) WHERE m.code = 'cover-side';

UPDATE game_machines SET parent_state_id = (SELECT id FROM game_machine_states WHERE engine_code = 'role.first_defender') WHERE code = 'engine-cover_shadow';
UPDATE game_machines SET parent_state_id = (SELECT id FROM game_machine_states WHERE engine_code = 'role.third_defender') WHERE code = 'engine-pressing_distance';
COMMIT;
