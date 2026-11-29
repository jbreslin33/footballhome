-- 5107: the HUD's out-of-possession heading for the machines every defender runs, whatever his layer (mig 5105).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Game HUD — layer: whole team', 'taxonomy', 'hud_layer_team', 'Everyone — the block', 919, true, false);
