-- 5155: #football-taxonomy = one flat row of ENTITY TYPES (owner 11/30: "are they not all equal as things we need to model?"):
-- no group layer, so the group words go.
DELETE FROM message_templates WHERE kind = 'taxonomy' AND tier IN ('tab_g_ideas', 'tab_g_shape', 'tab_g_skills', 'tab_g_people', 'tab_g_engine');
