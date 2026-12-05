-- 5379: ⚖️ Law 7.2 — the half-time interval, for humans (owner 12/05: "so by defualt skip 15 minute half but option to
-- leave it on like if they are humans playing? so they get a break?").
-- The server (GameServer::startInterval) takes the interval only when a human holds a slot at the half-time whistle:
-- the World waits on the second half's kick-off for interval_min minutes, clients count it down (INTERVAL 0x52, 2.13),
-- and any human in the match (or an admin) may end it early (the Law: at most fifteen). A match of brains alone plays
-- straight on, as before. Drills (practice rooms) take none.
BEGIN;

UPDATE game_law_measures
   SET code = 'interval_min',
       title = 'Half-time interval',
       what = 'Players are entitled to an interval of at most 15 minutes; the competition states it, only the referee changes it. Ours: 15 when a human holds a player at the whistle (any of them may end it early); brains alone play straight on.',
       value = 15, in_engine = true
 WHERE law_id = 7 AND code = 'interval_max_min';

UPDATE game_ref_judgements
   SET cue_call = 'Half-time with a human holding a player → up to 15 minutes off, the World waiting on the kick-off (any human in the match may end it early); brains alone → the second half kicks off at once.',
       status = 'wired'
 WHERE id = 42 AND code = 'half-time-interval';

-- The words on the game page (frontend/js/game/client.js say()): the scoreboard during the interval, and the button.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'game_play', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Game half-time — scoreboard',   'board_half_time', 'HALF-TIME {left}', 30),
    ('Game half-time — ready button', 'btn_ready_2h',    '▶ READY FOR THE SECOND HALF', 31)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'game_play' AND m.tier = v.tier);

UPDATE game_taxonomy_categories
   SET gap = replace(gap, 'half-time interval, medical breaks', 'medical breaks')
 WHERE code = 'laws';
COMMIT;
