-- 5079 (2026-11-28): every class member has ONE declared signature — the interface every class shares (owner 11/28: "i am fine
-- also with list of vars and methods but your display is confusing" · "methods would have return type, method name and params
-- right?"). A method: return type, name, parameters; a variable: type, name, unit. The Classes tab lists each class like code.
BEGIN;
CREATE TABLE game_class_member_types (
  kind text NOT NULL CHECK (kind IN ('var', 'method')), name text NOT NULL, type text NOT NULL, params text NOT NULL DEFAULT '',
  doc text NOT NULL DEFAULT '', unit text NOT NULL DEFAULT '', PRIMARY KEY (kind, name));
INSERT INTO game_class_member_types (kind, name, type, params, doc) VALUES
 ('method', 'out_of_possession', 'RoleState', 'Situation s', 'what he does when they have the ball — the Role state he takes'),
 ('method', 'in_possession', 'Action', 'Situation s', 'what he does when we have the ball'),
 ('method', 'press_trigger', 'bool', 'Event e', 'does this event send him to press? (a Role transition 3rd → 1st defender)'),
 ('method', 'press_approach', 'ApproachWay', 'Player carrier', 'how he runs in on the carrier (Press: how does he run in?)'),
 ('method', 'press', 'PressPhase', 'Player carrier', 'the press itself: approach, arrival, then the 1v1'),
 ('method', 'marking', 'Player', 'Opponents them', 'who he marks'),
 ('method', 'angle', 'Lane', 'Player carrier', 'the pass he hides in his cover shadow'),
 ('method', 'take_on', 'CarryWay', 'Player defender', 'how he beats his man'),
 ('method', 'finish', 'ShotWay', 'Chance c', 'how he finishes'),
 ('method', 'habit', 'Modifier', 'Situation s', 'what he does differently from the plan, every time'),
 ('method', 'signature', 'Action', 'Situation s', 'the thing that defines the role');
INSERT INTO game_class_member_types (kind, name, type, doc, unit) VALUES
 ('var', 'oop_shape', 'Shape', 'the shape out of possession', ''),
 ('var', 'block_height', 'Height', 'where the block engages: high, mid or low', ''),
 ('var', 'line_depth', 'int', 'the back line', '% of the pitch from our goal'),
 ('var', 'spot', 'Spot', 'where this slot stands (across, depth on the 0-100 pitch)', ''),
 ('var', 'depth_shift', 'int', 'this slot moved deeper (−) or higher (+)', 'pitch %'),
 ('var', 'width_shift', 'int', 'this slot moved narrower (−) or wider (+)', 'pitch %'),
 ('var', 'role', 'RoleClass', 'the role this slot asks for', ''),
 ('var', 'matchup', 'Player', 'who this slot marks', ''),
 ('var', 'knows:', 'Percent', 'how well he knows this card', '%'),
 ('var', 'demand:', 'Weight', 'how much this role needs that attribute (1-12)', '');
INSERT INTO game_class_member_types (kind, name, type, doc, unit)
SELECT 'var', a, 'int', 'attribute', '0-100' FROM unnest(ARRAY['pace','acceleration','stamina','positioning','pressing','marking','passing',
  'first_touch','dribbling','finishing','reading','heading','strength','goalkeeping']) a;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: inherited fold', 'taxonomy', 'cls_inherited_fold', 'inherited: {n} (from {from})', 858, true, false),
 ('Football', 'Taxonomy — classes: the board', 'taxonomy', 'cls_the_board', 'the {code} board', 859, true, false);
COMMIT;
