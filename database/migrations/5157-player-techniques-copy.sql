-- 5157: the 📊 Technique ratings row on a player's sheet (mig 5156, R4).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — player techniques', 'taxonomy', 'pp_techniques', '📊 Technique ratings', 975, true, false),
 ('Football', 'Taxonomy — player techniques none', 'taxonomy', 'pp_tq_none', 'No technique measured often enough yet — he takes his attributes'' numbers.', 976, true, false),
 ('Football', 'Taxonomy — player techniques note', 'taxonomy', 'pp_tq_note', 'His percentile among PL 2015/16 players (success, shrunk toward the league). ⛔ Not in the engine yet — R3 makes each one scale that technique.', 977, true, false),
 ('Football', 'Taxonomy — player techniques all', 'taxonomy', 'pp_tq_all', 'All {n} of his technique ratings', 978, true, false),
 ('Football', 'Taxonomy — player techniques tip', 'taxonomy', 'pp_tq_tip', '{n} attempts, {s}% came off', 979, true, false);
