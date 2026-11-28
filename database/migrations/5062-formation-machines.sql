-- 5062 (2026-11-28): FORMATION as machines (owner 11/28: "i would argue that each formation is prob a state in a machine
-- then each one has a state machine with all its variations lol. there are many ways to play 442 etc"). Built FROM the
-- formation catalogue (game_formation_families, mig 1938): one state per top-level family; every family with variations
-- gets its own sub-machine ("4-4-2: which version?") whose states are the base shape + each variation. The live state =
-- his team's formation (the engine plays one per team today; Structure / Game plan choose between several later).
BEGIN;
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, engine_code, note, sort_order)
VALUES ('formation', 'Formation', 'player', NULL, NULL, 'design', 'formation',
        'Which formation his side is in — one state per family in the formation catalogue (the Formations tab). Each family''s versions are its own machine inside it. The plan sets it; Structure (by phase / block) and Game plan (A / B) choose between a team''s formations later.', 5);
INSERT INTO game_machine_states (machine_id, code, title, status, sort_order)
SELECT (SELECT id FROM game_machines WHERE code = 'formation'), 'f_' || regexp_replace(g.code, '[^a-zA-Z0-9]+', '_', 'g'),
       g.title || CASE WHEN g.phase = 'historic' THEN ' (historic)' ELSE '' END, 'design', row_number() OVER (ORDER BY g.sort_order, g.id)
  FROM game_formation_families g WHERE g.parent_id IS NULL;
-- a sub-machine per family that has variations: the base shape + each variation
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, engine_code, note, sort_order)
SELECT 'formation-' || g.code, g.title || ': which version?', 'player', NULL,
       (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id
         WHERE m.code = 'formation' AND s.code = 'f_' || regexp_replace(g.code, '[^a-zA-Z0-9]+', '_', 'g')),
       'design', 'formation_' || regexp_replace(g.code, '[^a-zA-Z0-9]+', '_', 'g'),
       'The versions of the ' || g.title || ' in the formation catalogue. ' || g.definition, 0
  FROM game_formation_families g
 WHERE g.parent_id IS NULL AND EXISTS (SELECT 1 FROM game_formation_families c WHERE c.parent_id = g.id);
INSERT INTO game_machine_states (machine_id, code, title, status, sort_order)
SELECT m.id, 'f_' || regexp_replace(v.code, '[^a-zA-Z0-9]+', '_', 'g'),
       CASE WHEN v.id = g.id THEN 'The base ' || g.title ELSE v.title || CASE WHEN v.title <> v.code THEN ' (' || v.code || ')' ELSE '' END END,
       'design', CASE WHEN v.id = g.id THEN 0 ELSE row_number() OVER (PARTITION BY g.id ORDER BY v.sort_order, v.id) END
  FROM game_formation_families g
  JOIN game_machines m ON m.code = 'formation-' || g.code
  JOIN game_formation_families v ON v.id = g.id OR v.parent_id = g.id;
COMMIT;
-- (same day) a version's code only in brackets when its name is not already the code
UPDATE game_machine_states s SET title = regexp_replace(s.title, ' \(([^()]*)\)$', '')
  FROM game_machines m WHERE m.id = s.machine_id AND m.code LIKE 'formation-%' AND s.title ~ '\(in possession\) \(';
