-- 5086: variants are named for the JOB, not the man (owner 11/28: "does it need to be called firmino lol").
-- Who plays a variant is computed (the role he rates best in); the class says what the 9 does.
BEGIN;
UPDATE game_classes SET code = 'klopp433_9_false9', variant = 'false9',
       title = 'Klopp''s Liverpool 4-3-3 · 9 — false 9' WHERE code = 'klopp433_9_firmino';
UPDATE game_classes SET code = 'klopp433_9_runner', variant = 'runner',
       title = 'Klopp''s Liverpool 4-3-3 · 9 — runner' WHERE code = 'klopp433_9_origi';
UPDATE game_class_vars SET note = 'drops onto their 6, links the front three'
 WHERE var = 'role' AND class_id = (SELECT id FROM game_classes WHERE code = 'klopp433_9_false9');
COMMIT;
