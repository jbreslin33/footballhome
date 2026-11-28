-- 5041 (2026-11-28): 🔀 STATE MACHINES — the proposal (owner 11/28: "we need to see if we are happy with state
-- machines first … all concepts in a state machine and all player actions" · "a state machines page under taxonomy" ·
-- "it would be a proposal and fit all things under it. then we can implement if we think its good enough" · "its
-- like a design doc and not implemented. then we would implement from it").
-- Every behaviour concept gets a home: a state of a machine. Built (status engine) = the game runs it; Proposal
-- (status design) = the design doc the C++ is built from, one machine at a time. DB + page only; engine untouched.
BEGIN;
-- moments for the machines 5038 left without one (the page groups by moment; none = every moment)
UPDATE game_machines SET moment = 'in_possession' WHERE code = 'decisions-on_ball';
UPDATE game_machines SET moment = 'out_of_possession' WHERE code IN ('decisions-hold_block','marking-steps','press-phases','press-approach','press-arrival','duel-ways');

INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('ip-team-ways', 'Our ball, team: which way we go', 'team', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'in_possession'), 'design', 'The teams choice of how to move the ball right now; one at a time.', 201);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('ip-shape', 'Our ball, team: the shape we take', 'team', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'in_possession'), 'design', 'The in-possession shape (the second shape still owed): where the lines and pivots stand.', 202);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('rest-defence', 'Our ball, team: who stays back', 'team', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'in_possession'), 'design', 'Who holds behind the ball so a loss is not a counter.', 203);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('support-ways', 'Support: how he offers', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'player-job' AND s.code = 'support'), 'design', 'Off the ball, near the ball: one way of offering at a time.', 204);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('receive-ways', 'Receiving: how he takes it', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'player-job' AND s.code = 'receive'), 'design', 'From the shoulder check to the first touch.', 205);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('run-ways', 'Runs: which run', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'player-job' AND s.code = 'run_line'), 'design', 'The run in behind and its variants.', 206);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('box-ways', 'Attacking the box: where and when', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'player-job' AND s.code = 'attack_box'), 'design', 'Who goes where when the ball is wide.', 207);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('carry-ways', 'Carrying: how he takes it on', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'decisions-on_ball' AND s.code = 'dribble'), 'design', 'With the ball at his feet.', 208);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('pass-ways', 'Passing: which pass', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'decisions-on_ball' AND s.code = 'pass'), 'design', 'How and when the pass goes.', 209);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('shot-ways', 'Shooting: which shot', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'decisions-on_ball' AND s.code = 'shoot'), 'design', '', 210);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('cross-ways', 'Crossing: which cross', 'player', 'in_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'decisions-on_ball' AND s.code = 'cross'), 'design', '', 211);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('back-line', 'Their ball, team: the back line', 'team', 'out_of_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'defending_block'), 'design', 'The line steps, holds or drops together.', 212);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('block-ways', 'Their ball, team: block height and shape', 'team', 'out_of_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'defending_block'), 'design', 'Where we engage and how compact.', 213);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('press-triggers', 'Their ball, team: when we press', 'team', 'out_of_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'defending_block'), 'design', 'Team triggers; the single-man triggers are arrows on Player job.', 214);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('intercept-ways', 'Intercept: how he gets it', 'player', 'out_of_possession', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'player-job' AND s.code = 'intercept'), 'design', '', 215);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('box-defence', 'Their ball: defending our box', 'player', 'out_of_possession', NULL, 'design', 'Crosses, cut-backs, the spot.', 216);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('lose-team', 'We just lost it, team: counter-press or drop', 'team', 'to_defend', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'defensive_transition'), 'design', 'The first seconds after the loss.', 217);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('lose-ways', 'We just lost it: what he does', 'player', 'to_defend', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'defensive_transition'), 'design', '', 218);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('win-ways', 'We just won it: strike or keep', 'team', 'to_attack', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'attacking_transition'), 'design', 'The first seconds after the regain.', 219);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('set-ours', 'Our set piece', 'team', 'set_piece', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'our_set_piece'), 'design', '', 220);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('set-theirs', 'Their set piece', 'team', 'set_piece', (SELECT s.id FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id WHERE m.code = 'team-phase' AND s.code = 'their_set_piece'), 'design', '', 221);
INSERT INTO game_machines (code, title, scope, moment, parent_state_id, status, note, sort_order) VALUES ('ball-read', 'Ball read: open or closed', 'player', NULL, NULL, 'design', 'Is the man on the ball free to pass forward? Everyone reads it, both ways.', 4);
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order) SELECT id, 'open', 'Open ball: he can play forward', 185, 'design', 1 FROM game_machines WHERE code = 'ball-read';
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order) SELECT id, 'closed', 'Closed ball: he is under pressure', NULL, 'design', 2 FROM game_machines WHERE code = 'ball-read';
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c69', 69, 1), ('c79', 79, 2), ('c223', 223, 3), ('c72', 72, 4), ('c57', 57, 5), ('c96', 96, 6), ('c97', 97, 7), ('c221', 221, 8), ('c206', 206, 9), ('c90', 90, 10), ('c91', 91, 11), ('c89', 89, 12), ('c82', 82, 13), ('c237', 237, 14), ('c76', 76, 15), ('c229', 229, 16)) v(code, cid, so) WHERE m.code = 'ip-team-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c13', 13, 1), ('c85', 85, 2), ('c86', 86, 3), ('c211', 211, 4), ('c37', 37, 5), ('c77', 77, 6), ('c208', 208, 7), ('c209', 209, 8), ('c54', 54, 9), ('c83', 83, 10), ('c87', 87, 11), ('c210', 210, 12), ('c195', 195, 13), ('c181', 181, 14)) v(code, cid, so) WHERE m.code = 'ip-shape' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c70', 70, 1), ('c88', 88, 2), ('c201', 201, 3), ('c197', 197, 4), ('c80', 80, 5), ('c240', 240, 6), ('c255', 255, 7)) v(code, cid, so) WHERE m.code = 'rest-defence' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c4', 4, 1), ('c183', 183, 2), ('c182', 182, 3), ('c93', 93, 4), ('c159', 159, 5), ('c196', 196, 6), ('c55', 55, 7), ('c56', 56, 8), ('c84', 84, 9), ('c41', 41, 10), ('c42', 42, 11), ('c43', 43, 12), ('c238', 238, 13), ('c202', 202, 14), ('c203', 203, 15), ('c224', 224, 16), ('c222', 222, 17), ('c199', 199, 18), ('c228', 228, 19), ('c81', 81, 20), ('c14', 14, 21), ('c227', 227, 22)) v(code, cid, so) WHERE m.code = 'support-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c33', 33, 1), ('c34', 34, 2), ('c31', 31, 3), ('c225', 225, 4), ('c218', 218, 5), ('c94', 94, 6)) v(code, cid, so) WHERE m.code = 'receive-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c30', 30, 1), ('c194', 194, 2), ('c200', 200, 3), ('c217', 217, 4), ('c98', 98, 5), ('c180', 180, 6), ('c184', 184, 7)) v(code, cid, so) WHERE m.code = 'run-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c100', 100, 1), ('c40', 40, 2), ('c236', 236, 3)) v(code, cid, so) WHERE m.code = 'box-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c35', 35, 1), ('c39', 39, 2), ('c62', 62, 3), ('c32', 32, 4), ('c161', 161, 5), ('c24', 24, 6), ('c95', 95, 7), ('c78', 78, 8)) v(code, cid, so) WHERE m.code = 'carry-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c61', 61, 1), ('c92', 92, 2), ('c60', 60, 3), ('c204', 204, 4), ('c205', 205, 5), ('c66', 66, 6), ('c65', 65, 7), ('c226', 226, 8), ('c212', 212, 9)) v(code, cid, so) WHERE m.code = 'pass-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c8', 8, 1), ('c231', 231, 2)) v(code, cid, so) WHERE m.code = 'shot-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c99', 99, 1)) v(code, cid, so) WHERE m.code = 'cross-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c9', 9, 1), ('c15', 15, 2), ('c71', 71, 3), ('c28', 28, 4), ('c264', 264, 5)) v(code, cid, so) WHERE m.code = 'back-line' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c116', 116, 1), ('c67', 67, 2), ('c165', 165, 3), ('c115', 115, 4), ('c17', 17, 5), ('c36', 36, 6), ('c44', 44, 7), ('c111', 111, 8), ('c104', 104, 9), ('c193', 193, 10), ('c215', 215, 11), ('c122', 122, 12)) v(code, cid, so) WHERE m.code = 'block-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c68', 68, 1), ('c103', 103, 2), ('c112', 112, 3), ('c109', 109, 4), ('c166', 166, 5), ('c254', 254, 6), ('c253', 253, 7)) v(code, cid, so) WHERE m.code = 'press-triggers' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c47', 47, 1), ('c102', 102, 2)) v(code, cid, so) WHERE m.code = 'intercept-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c125', 125, 1), ('c126', 126, 2), ('c127', 127, 3), ('c245', 245, 4), ('c63', 63, 5)) v(code, cid, so) WHERE m.code = 'box-defence' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c16', 16, 1), ('c250', 250, 2), ('c251', 251, 3), ('c230', 230, 4), ('c252', 252, 5), ('c49', 49, 6)) v(code, cid, so) WHERE m.code = 'lose-team' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c0', 0, 1), ('c134', 134, 2), ('c51', 51, 3), ('c133', 133, 4), ('c261', 261, 5), ('c132', 132, 6), ('c235', 235, 7), ('c50', 50, 8)) v(code, cid, so) WHERE m.code = 'lose-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c135', 135, 1), ('c52', 52, 2), ('c141', 141, 3), ('c207', 207, 4), ('c53', 53, 5), ('c136', 136, 6), ('c137', 137, 7), ('c198', 198, 8)) v(code, cid, so) WHERE m.code = 'win-ways' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c143', 143, 1), ('c144', 144, 2), ('c213', 213, 3), ('c239', 239, 4), ('c147', 147, 5), ('c146', 146, 6), ('c145', 145, 7)) v(code, cid, so) WHERE m.code = 'set-ours' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c142', 142, 1), ('c258', 258, 2), ('c234', 234, 3), ('c148', 148, 4), ('c259', 259, 5), ('c244', 244, 6)) v(code, cid, so) WHERE m.code = 'set-theirs' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c123', 123, 50), ('c124', 124, 51), ('c150', 150, 52), ('c186', 186, 53), ('c187', 187, 54), ('c170', 170, 55), ('c241', 241, 56), ('c242', 242, 57), ('c248', 248, 58), ('c167', 167, 59), ('c38', 38, 60), ('c107', 107, 61)) v(code, cid, so) WHERE m.code = 'marking-steps' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c154', 154, 50), ('c171', 171, 51)) v(code, cid, so) WHERE m.code = 'eyes' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c163', 163, 50), ('c169', 169, 51), ('c267', 267, 52), ('c268', 268, 53), ('c269', 269, 54), ('c270', 270, 55), ('c188', 188, 56)) v(code, cid, so) WHERE m.code = 'engine-cover_shadow' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c10', 10, 50), ('c108', 108, 51), ('c272', 272, 52), ('c265', 265, 53)) v(code, cid, so) WHERE m.code = 'press-arrival' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c118', 118, 50), ('c119', 119, 51), ('c260', 260, 52), ('c247', 247, 53), ('c233', 233, 54), ('c214', 214, 55), ('c117', 117, 56)) v(code, cid, so) WHERE m.code = 'engine-cover' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c45', 45, 50), ('c46', 46, 51)) v(code, cid, so) WHERE m.code = 'engine-double_team' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c129', 129, 50)) v(code, cid, so) WHERE m.code = 'engine-loose_ball' AND c.id = v.cid;
INSERT INTO game_machine_states (machine_id, code, title, concept_id, status, sort_order)
SELECT m.id, v.code, c.title, c.id, 'design', v.so FROM game_machines m, game_concepts c,
 (VALUES ('c7', 7, 50), ('c73', 73, 51), ('c75', 75, 52), ('c246', 246, 53)) v(code, cid, so) WHERE m.code = 'decisions-keeper' AND c.id = v.cid;

-- No team brain (mig 5039): the team-wide proposals are run by EACH player from the plan and the calls.
UPDATE game_machines SET scope = 'player', title = regexp_replace(title, ', team:', ':'),
       note = btrim(note || ' Each player runs this himself from the plan and the calls (no team brain, mig 5039).')
 WHERE status = 'design' AND scope = 'team';
UPDATE game_machines SET note = replace(note, 'The teams choice', 'The team''s choice') WHERE code = 'ip-team-ways';

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy of Football — tab: state machines', 'taxonomy', 'tab_machines', '🔀 State machines', 699, true, false),
 ('Football', 'Taxonomy of Football — state machines intro', 'taxonomy', 'sm_intro', 'The design doc for how a player thinks. Every concept lives in a state of a machine: a player is in exactly one state of each machine, the top machines run side by side, and a state can open a smaller machine inside it. ⚙️ Built = the game runs it today. ✏️ Proposal = designed, not built: we agree it here, then build it into the engine from this page one machine at a time and it turns Built.', 780, true, false),
 ('Football', 'Taxonomy of Football — state machines: coverage line', 'taxonomy', 'sm_cover', '{h} of {n} concepts have a home · {b} machines built · {p} proposed', 781, true, false),
 ('Football', 'Taxonomy of Football — state machines: status built', 'taxonomy', 'sm_built', '⚙️ Built', 782, true, false),
 ('Football', 'Taxonomy of Football — state machines: status proposal', 'taxonomy', 'sm_proposal', '✏️ Proposal', 783, true, false),
 ('Football', 'Taxonomy of Football — state machines: inside', 'taxonomy', 'sm_inside', 'inside {m} → {s}', 784, true, false),
 ('Football', 'Taxonomy of Football — state machines: opens', 'taxonomy', 'sm_opens', 'opens', 785, true, false),
 ('Football', 'Taxonomy of Football — state machines: every moment', 'taxonomy', 'sm_every', 'Every moment', 786, true, false),
 ('Football', 'Taxonomy of Football — state machines: all pill', 'taxonomy', 'sm_all', 'All', 787, true, false),
 ('Football', 'Taxonomy of Football — state machines: built-only pill', 'taxonomy', 'sm_f_engine', '⚙️ Built only', 788, true, false),
 ('Football', 'Taxonomy of Football — state machines: proposal-only pill', 'taxonomy', 'sm_f_design', '✏️ Proposal only', 789, true, false),
 ('Football', 'Taxonomy of Football — state machines: homeless', 'taxonomy', 'sm_homeless', 'Concepts with no home yet ({n})', 790, true, false),
 ('Football', 'Taxonomy of Football — state machines: none homeless', 'taxonomy', 'sm_homeless_none', 'Every concept has a home.', 791, true, false),
 ('Football', 'Taxonomy of Football — state machines: not machines', 'taxonomy', 'sm_not_machines', 'Styles and calls are not machines: a style sets how often a machine picks a state, a call is an arrow one player gives another. {s} styles · {c} calls.', 792, true, false);
COMMIT;
