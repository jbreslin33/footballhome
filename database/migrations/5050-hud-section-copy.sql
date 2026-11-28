-- 5050 (2026-11-28): game-screen HUD laid out by phase (docs/machine-sync-plan.md §5): the two section names that
-- are not game_moments rows. Owner: "have the machines on the hud like described".
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Game HUD — section: what he reads', 'taxonomy', 'hud_reads', 'What he reads', 796, true, false),
 ('Football', 'Game HUD — section: what he is doing', 'taxonomy', 'hud_actions', 'What he is doing', 797, true, false);
COMMIT;
