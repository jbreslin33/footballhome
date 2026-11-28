-- 5056 (2026-11-28): owner — "just call it possession right? its the player's judgement of what the possession state is".
BEGIN;
UPDATE game_machines SET title = 'Possession',
       note = 'His own judgement of the possession state — ours, theirs, just won, just lost, loose, dead — from what he has seen or heard, not the truth, so players switch at different moments. Always awake; the root every other machine hangs from.'
 WHERE code = 'possession-read';
UPDATE game_engine_terms SET title = 'Possession' WHERE kind = 'machine' AND code = 'possession_read';
COMMIT;
