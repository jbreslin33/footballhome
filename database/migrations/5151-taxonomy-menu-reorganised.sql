-- 5151: #football-taxonomy reorganised (owner 11/30): 📜 Ideas = Principles · Concepts (Defending folded in as the out-of-possession
-- moment) · Styles · Game models · Laws; 🧩 Shape = Formations · Roles; 🦶 Skills = Techniques · Ratings · How players learn;
-- ⚙️ Engine = State machines · Classes · Behaviours · Measures. The new pills' words + the Ratings tab's.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — tab laws', 'taxonomy', 'tab_laws', '⚖️ Laws', 910, true, false),
 ('Football', 'Taxonomy — tab roles', 'taxonomy', 'tab_roles', '🎽 Roles', 911, true, false),
 ('Football', 'Taxonomy — tab measures', 'taxonomy', 'tab_measures', '📏 Measures', 912, true, false),
 ('Football', 'Taxonomy — tab ratings', 'taxonomy', 'tab_ratings', '📊 Ratings', 913, true, false),
 ('Football', 'Taxonomy — defending view concepts', 'taxonomy', 'def_v_concepts', '🧠 Concepts', 914, true, false),
 ('Football', 'Taxonomy — ratings lead', 'taxonomy', 'rt_lead', '{n} ratings every player has today; {w} of them drive the engine, the rest are not in the engine yet. Every rating must work in the engine, and every technique gets its own rating next (R3).', 915, true, false),
 ('Football', 'Taxonomy — rating engine yes', 'taxonomy', 'rt_engine_yes', '✅ drives the engine', 916, true, false),
 ('Football', 'Taxonomy — rating engine no', 'taxonomy', 'rt_engine_no', '⛔ not in the engine yet', 917, true, false),
 ('Football', 'Taxonomy — rating moves', 'taxonomy', 'rt_moves', 'moves {f}', 918, true, false),
 ('Football', 'Taxonomy — rating cat physical', 'taxonomy', 'rt_cat_physical', '🏃 Physical', 919, true, false),
 ('Football', 'Taxonomy — rating cat technical', 'taxonomy', 'rt_cat_technical', '🦶 Technical', 920, true, false),
 ('Football', 'Taxonomy — rating cat mental', 'taxonomy', 'rt_cat_mental', '🧠 Mental', 921, true, false),
 ('Football', 'Taxonomy — rating cat goalkeeping', 'taxonomy', 'rt_cat_goalkeeping', '🧤 Goalkeeping', 922, true, false);
UPDATE message_templates SET body = '🔧 Behaviours' WHERE kind = 'taxonomy' AND tier = 'tab_engine';
