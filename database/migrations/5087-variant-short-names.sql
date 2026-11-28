-- 5087: shorter variant names (owner 11/28: "or just Klopp_false_9") — the plan and the number are already its place.
BEGIN;
UPDATE game_classes SET code = 'klopp_false_9', title = 'Klopp''s false 9' WHERE code = 'klopp433_9_false9';
UPDATE game_classes SET code = 'klopp_running_9', title = 'Klopp''s running 9' WHERE code = 'klopp433_9_runner';
COMMIT;
