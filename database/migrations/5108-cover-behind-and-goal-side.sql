-- 5108: cover is goal-side, and it can come from BEHIND (owner 11/28: "yes add both").
--   "Which side of the 1st?" gains Behind — the classic 2nd defender: the centre-back behind and inside the full-back
--   who presses. In the engine (Recognize) only men goal-side of the 1st and near him count as his 2nd / 3rd; a man
--   level with the ball but nearer their goal covers nothing.
BEGIN;
INSERT INTO game_machine_states (machine_id, code, title, status, engine_code, sort_order)
SELECT id, 'behind', 'Behind him (goal side)', 'engine', 'cover_side.behind', 3 FROM game_machines WHERE code = 'cover-side';
UPDATE game_machines SET note = 'A 2nd (or 3rd, 4th…) defender is on the 1st''s left or right — as the team defends, facing up the pitch — or behind him, goal side (the centre-back covering his full-back). Only men goal-side of the 1st cover him; two 2nds = one each side.'
 WHERE code = 'cover-side';
UPDATE game_machine_states SET title = '2nd defender — goal-side cover, either side of the 1st or behind him' WHERE engine_code = 'role.second_defender';
COMMIT;
