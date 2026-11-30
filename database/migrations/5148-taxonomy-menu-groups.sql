-- 5148: the #football-taxonomy menu the app's way (owner 11/30: "simple pills", "hierarchical menus"): a row of groups, then
-- the open group's pills (no counts). The groups' words; the pills keep their own tab_* rows.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — menu group ideas', 'taxonomy', 'tab_g_ideas', '📜 Ideas', 900, true, false),
 ('Football', 'Taxonomy — menu group shape', 'taxonomy', 'tab_g_shape', '🧩 Shape', 901, true, false),
 ('Football', 'Taxonomy — menu group skills', 'taxonomy', 'tab_g_skills', '🦶 Skills', 902, true, false),
 ('Football', 'Taxonomy — menu group people', 'taxonomy', 'tab_g_people', '👥 People', 903, true, false),
 ('Football', 'Taxonomy — menu group engine', 'taxonomy', 'tab_g_engine', '⚙️ Engine', 904, true, false);
