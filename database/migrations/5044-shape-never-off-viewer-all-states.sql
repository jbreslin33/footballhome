-- 5044 (2026-11-28): Shape never switches off (owner agreed 11/28: "i agree with the shape state") — the job
-- "Nothing particular" means Shape drives him; overridden, Shape still tracks his spot. Viewers show EVERY machine
-- in fixed rows ("show all states on game screen so that they are not changing spots … same with learning screen.
-- but can be all toggled off"): copy for the 🧠 toggle and the asleep cell.
BEGIN;
UPDATE game_machines SET note = 'The default layer: whenever nothing more particular wants him, he slots into his spot in the team''s shape — in every phase. It NEVER switches off: when another machine takes him (press, mark, a run, the ball), "What is his job right now?" says who is driving him, while Shape keeps tracking his spot — so he knows where to go back to, and team-mates know the gap he left. The state follows his own read of whose ball it is; where exactly his spot is comes from the plan''s formation and the boxes inside each state.'
 WHERE code = 'decisions-hold_block';
UPDATE game_machine_states SET title = 'Nothing particular: Shape drives him (any phase)'
 WHERE machine_id = (SELECT id FROM game_machines WHERE code = 'player-job') AND code = 'hold_block';
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Concept viewer — 🧠 states toggle', 'taxonomy', 'view_states_toggle', '🧠 States', 900, true, false),
 ('Football', 'Concept viewer — 🧠 states toggle tooltip', 'taxonomy', 'view_states_toggle_title', 'Show or hide every machine''s state for the player followed', 901, true, false),
 ('Football', 'Concept viewer — a machine that is asleep', 'taxonomy', 'view_asleep', '—', 902, true, false);
COMMIT;
