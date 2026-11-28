-- 5053 (2026-11-28): the concept cards under a state read as cards, not states (owner: "so i see 6 states in this state machine?" — it has 8; the 5 under Pick up his man are cards).
UPDATE message_templates SET body = 'Cards' WHERE kind = 'taxonomy' AND tier = 'sm_cards';
