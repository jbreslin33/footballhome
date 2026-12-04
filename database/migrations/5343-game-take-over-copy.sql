-- 5343: 🎮 Take over a player on the game page — the words (owner 12/03: "should we put a human controled
-- player in now? we would need to show keyboard controls" · "at least option to take them over" · "the human part
-- is not a priority it just needs to be able to be done. open enough design").
-- The match still just plays; 🎮 TAKE OVER (in the ☰ menu's watch box) takes the man you're watching or the next one
-- you tap, Esc / 🤖 GIVE BACK returns him to his brain. A human replaces only his decisions: the server's Intent
-- (PROTOCOL.md §4), his ratings and body stay his. frontend/js/game/input.js + client.js; no engine change.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'game_play', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Game take over — button',               'btn_take',        '🎮 TAKE OVER', 1),
    ('Game take over — button while picking', 'btn_take_pick',   '🎮 TAP A PLAYER', 2),
    ('Game take over — give back button',     'btn_give_back',   '🤖 GIVE BACK', 3),
    ('Game take over — card title',           'card_title',      'You are {name}', 10),
    ('Game take over — card hide',            'card_hide',       'hide', 11),
    ('Game take over — card show',            'card_show',       'keys', 12),
    ('Game take over — move key',             'key_move',        'WASD / ↑↓←→', 13),
    ('Game take over — move',                 'do_move',         'run (up = away from the camera)', 14),
    ('Game take over — pass',                 'act_pass',        'pass', 15),
    ('Game take over — loft',                 'act_loft',        'lofted ball', 16),
    ('Game take over — shoot',                'act_shoot',       'shoot', 17),
    ('Game take over — tackle',               'act_tackle',      'tackle', 18),
    ('Game take over — dive',                 'act_dive',        'dive (keeper)', 19),
    ('Game take over — give back',            'do_give_back',    'give him back to the AI', 20),
    ('Game take over — card note',            'card_note',       'A kick goes the way you push, else the way he faces. His speed and touch are his own ratings.', 21),
    ('Game take over — card note (touch)',    'card_note_touch', 'Drag on the lower screen to run; the round buttons kick. His speed and touch are his own ratings.', 22)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'game_play' AND m.tier = v.tier);
COMMIT;
