-- 5147: the words of the 🧠 Brain row on #football-taxonomy → 🏃 Players → a player's sheet (mig 5146, brain slice 1).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — brain label', 'taxonomy', 'pp_brain', '🧠 Brain', 980, true, false),
 ('Football', 'Taxonomy — brain lead', 'taxonomy', 'pp_brain_lead', '{name} ({band}): on {coach} of the {n} things the engine knows, the current coach''s way wins{rest}.', 981, true, false),
 ('Football', 'Taxonomy — brain rest habit', 'taxonomy', 'pp_brain_rest_habit', ' · on {n} his own way from growing up wins', 982, true, false),
 ('Football', 'Taxonomy — brain rest past', 'taxonomy', 'pp_brain_rest_past', ' · on {n} an old coach''s way wins', 983, true, false),
 ('Football', 'Taxonomy — brain note', 'taxonomy', 'pp_brain_note', 'Slice 1: the layers are labels — the game plays as before. Slice 4 lets them decide.', 984, true, false),
 ('Football', 'Taxonomy — brain closest', 'taxonomy', 'pp_brain_close', 'Closest calls — where another layer is nearest to winning', 985, true, false),
 ('Football', 'Taxonomy — brain beats', 'taxonomy', 'pp_brain_beats', '{win} {ws} beats {lose} {ls}', 986, true, false),
 ('Football', 'Taxonomy — brain all', 'taxonomy', 'pp_brain_all', 'All {n} concepts, every layer, where each lives (🗄 DB · 🎮 Game · ⚙️ C++)', 987, true, false),
 ('Football', 'Taxonomy — brain next', 'taxonomy', 'pp_brain_next', 'next best {n}', 988, true, false),
 ('Football', 'Taxonomy — brain trained', 'taxonomy', 'pp_brain_trained', 'trained {n}×', 989, true, false),
 ('Football', 'Taxonomy — brain own', 'taxonomy', 'pp_brain_own', 'his own', 990, true, false),
 ('Football', 'Taxonomy — brain default', 'taxonomy', 'pp_brain_default', 'his level''s default (game_brain_band_defaults) — no row of his own yet', 991, true, false),
 ('Football', 'Taxonomy — brain state', 'taxonomy', 'pp_brain_state', 'Machine state', 992, true, false),
 ('Football', 'Taxonomy — brain none', 'taxonomy', 'pp_brain_none', 'No brain rows yet', 993, true, false);
