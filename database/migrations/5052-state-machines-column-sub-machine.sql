-- 5052 (2026-11-28): State machines tab — the right-hand column is the state's sub-machine (owner 11/28: "rename it
-- to Opens or should it be sub state machine?").
UPDATE message_templates SET body = 'Sub-machine' WHERE kind = 'taxonomy' AND tier = 'sm_col_more';
