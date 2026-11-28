-- 5078 (2026-11-28): the Classes tab reads like a coach's sheet (owner: "i am confused at the class for generic 433. the
-- variables" · "all — does it say all and set") and can show each class as code ("why not show source code too? as a toggle").
-- Fix found on the way: the 4-3-3 board labels all three midfielders CM, so "the CDM screens the back four" applied to
-- nobody — it is the middle CM (slot 7, the 6), and he picks up their 10 rather than pressing their 8s.
BEGIN;
UPDATE game_class_methods SET position = 'CM#7' WHERE position = 'CDM' AND class_id = (SELECT id FROM game_classes WHERE code = 'g433');
INSERT INTO game_class_methods (class_id, position, method, machine_code, state_code, concept_id, how)
SELECT id, 'CM#7', 'marking', 'marking-steps', 'pick_up', 160, 'pick up their 10' FROM game_classes WHERE code = 'g433';
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: whole team', 'taxonomy', 'cls_whole_team', 'Whole team', 841, true, false),
 ('Football', 'Taxonomy — classes: whole player', 'taxonomy', 'cls_whole_player', 'Attributes and knowledge', 842, true, false),
 ('Football', 'Taxonomy — classes: each position', 'taxonomy', 'cls_each_position', 'Each position', 843, true, false),
 ('Football', 'Taxonomy — classes: col slot', 'taxonomy', 'cls_col_slot', 'Slot', 844, true, false),
 ('Football', 'Taxonomy — classes: col spot', 'taxonomy', 'cls_col_spot', 'Spot (across, depth)', 845, true, false),
 ('Football', 'Taxonomy — classes: col role', 'taxonomy', 'cls_col_role', 'Role it asks for', 846, true, false),
 ('Football', 'Taxonomy — classes: col marks', 'taxonomy', 'cls_col_marks', 'Marks', 847, true, false),
 ('Football', 'Taxonomy — classes: col other', 'taxonomy', 'cls_col_other', 'Other', 848, true, false),
 ('Football', 'Taxonomy — classes: from board', 'taxonomy', 'cls_from_board', 'from the {code} board', 849, true, false),
 ('Football', 'Taxonomy — classes: inherited from', 'taxonomy', 'cls_inherited', 'from {cls}', 850, true, false),
 ('Football', 'Taxonomy — classes: legend', 'taxonomy', 'cls_legend', 'Bright = this class sets it · faded = inherited (it says from which class).', 851, true, false),
 ('Football', 'Taxonomy — classes: code toggle', 'taxonomy', 'cls_code_toggle', '</> Show as code', 852, true, false),
 ('Football', 'Taxonomy — classes: var oop shape', 'taxonomy', 'cls_var_oop_shape', 'Shape out of possession', 853, true, false),
 ('Football', 'Taxonomy — classes: var block height', 'taxonomy', 'cls_var_block_height', 'Block height', 854, true, false),
 ('Football', 'Taxonomy — classes: var line depth', 'taxonomy', 'cls_var_line_depth', 'Back line', 855, true, false),
 ('Football', 'Taxonomy — classes: line depth value', 'taxonomy', 'cls_val_line_depth', '{v}% of the pitch from our goal (≈{m} m)', 856, true, false),
 ('Football', 'Taxonomy — classes: whole team methods', 'taxonomy', 'cls_methods_team', 'everyone', 857, true, false);
COMMIT;
