-- 5154: #football-taxonomy in four groups (owner 11/30 "why is shape not an idea?"): Shape folds into the first group, renamed
-- 📜 The game (Principles · Concepts · Styles · Game models · Formations · Roles · Laws); Skills · People · Engine as before.
UPDATE message_templates SET body = '📜 The game' WHERE kind = 'taxonomy' AND tier = 'tab_g_ideas';
DELETE FROM message_templates WHERE kind = 'taxonomy' AND tier = 'tab_g_shape';
