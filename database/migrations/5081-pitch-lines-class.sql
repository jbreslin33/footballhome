-- 5081: a Pitch class of static lines (owner 11/28: "those things can be static vars like theirBox = 18 yards.
-- halfWayLine is = to whatever that pitch half way line is calced at begin of game" · "the default would be distance
-- from their goal right? 30 yards out etc"). Every line = metres from THEIR goal line. Fixed ones are Law 1
-- constants (engine: core/World.cpp kPenaltyDepth 16.5); the rest are worked out at kickoff from the pitch length
-- (World pitch_half_x × 2). value = {"expr": how it is set, "m": what it comes to on a 105 m pitch}.
-- A plan's lineOfEngagement now POINTS at one of them: {"ref":"pitch","var":"halfway_line"}.
BEGIN;
ALTER TABLE game_classes DROP CONSTRAINT game_classes_kind_check;
ALTER TABLE game_classes ADD CONSTRAINT game_classes_kind_check CHECK (kind IN ('pitch', 'plan', 'role', 'player'));

INSERT INTO game_classes (kind, code, title, note, sort_order)
VALUES ('pitch', 'pitch', 'Pitch', 'Every line is measured from their goal line, the way a coach says "30 yards out". Fixed lines are Law 1; the rest are set at kickoff from this pitch''s length.', 0);

INSERT INTO game_class_vars (class_id, position, var, value, note)
SELECT (SELECT id FROM game_classes WHERE code = 'pitch'), '', v, e::jsonb, n FROM (VALUES
 ('length',             '{"expr":"set at kickoff","m":105}',       'goal line to goal line, from the pitch we play on'),
 ('their_goal_line',    '{"expr":"0","m":0}',                      'every line is measured from here'),
 ('their_six_yard_box', '{"expr":"5.5","m":5.5}',                  'Law 1: the goal area, 6 yards'),
 ('their_penalty_spot', '{"expr":"11","m":11}',                    'Law 1: 12 yards'),
 ('their_box',          '{"expr":"16.5","m":16.5}',                'Law 1: the 18-yard line'),
 ('their_third',        '{"expr":"length / 3","m":35}',            'the attacking third begins'),
 ('halfway_line',       '{"expr":"length / 2","m":52.5}',          'Law 1'),
 ('our_third',          '{"expr":"length × 2 / 3","m":70}',        'the defensive third begins'),
 ('our_box',            '{"expr":"length − 16.5","m":88.5}',       'our 18-yard line'),
 ('our_goal_line',      '{"expr":"length","m":105}',               '')
) t(v, e, n);

INSERT INTO game_class_member_types (kind, name, type, doc, unit) VALUES
 ('var', 'length',             'static Meters', 'the pitch length, set at kickoff', 'm'),
 ('var', 'their_goal_line',    'static Line', '', 'm'),
 ('var', 'their_six_yard_box', 'static const Line', '', 'm'),
 ('var', 'their_penalty_spot', 'static const Line', '', 'm'),
 ('var', 'their_box',          'static const Line', '', 'm'),
 ('var', 'their_third',        'static Line', '', 'm'),
 ('var', 'halfway_line',       'static Line', '', 'm'),
 ('var', 'our_third',          'static Line', '', 'm'),
 ('var', 'our_box',            'static Line', '', 'm'),
 ('var', 'our_goal_line',      'static Line', '', 'm')
ON CONFLICT (kind, name) DO UPDATE SET type = EXCLUDED.type, doc = EXCLUDED.doc, unit = EXCLUDED.unit;

UPDATE game_class_vars SET value = jsonb_build_object('ref', 'pitch', 'var',
         CASE value #>> '{}' WHEN 'their box' THEN 'their_box' WHEN 'halfway' THEN 'halfway_line' WHEN 'our half' THEN 'our_third' ELSE 'halfway_line' END),
       note = 'we start pressing here — the block itself moves with the ball'
 WHERE var = 'line_of_engagement';

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — classes: kind pitch', 'taxonomy', 'cls_kind_pitch', 'The pitch — its lines, every one measured from their goal', 903, true, false),
 ('Football', 'Taxonomy — classes: line from their goal', 'taxonomy', 'cls_from_goal', '{m} m · {yd} yd from their goal', 904, true, false);
COMMIT;
