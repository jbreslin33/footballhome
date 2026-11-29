-- 5122: REALLY — what the situation calls for, from where everyone actually is (football itself; docs/game-brains.md §7,
-- build step 3; owner 11/29 "step 3 go"). Not his perception: the referee's-eye truth the HUD sets beside what HE sees,
-- what his PLAN says and what he is DOING, so the gap shows. Rules (the owner's definitions): the ball nearer our goal
-- than him = Recovery; the nearest of us to the ball = Pressure; the nearest goal-side mate on each side of the
-- pressure man, within 15 m = Cover ("cover is either side of pressure"); everyone else goal-side = Balance ("anything
-- not in ball area"). Labels only.
BEGIN;
INSERT INTO game_machines (code, title, scope, moment, status, engine_code, note, sort_order)
VALUES ('really', 'Really: what does the situation call for?', 'player', 'out_of_possession', 'engine', 'really',
        'From where everyone actually is, not from what he sees: Pressure / Cover / Balance / Recovery.', 89);
INSERT INTO game_machine_states (machine_id, code, title, status, engine_code, sort_order)
SELECT m.id, v.code, v.title, 'engine', 'really.' || v.code, v.o FROM game_machines m, (VALUES
  ('pressure', 'Pressure — he is the nearest to the ball', 1),
  ('cover', 'Cover — the nearest mate off one shoulder of the pressure, goal-side', 2),
  ('balance', 'Balance — goal-side, away from the ball', 3),
  ('recovery', 'Recovery — the ball is past him', 4)) v(code, title, o)
 WHERE m.code = 'really';
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Game HUD — gap card title', 'taxonomy', 'hud_gap', 'Really · plan · sees · doing', 954, true, false),
 ('Football', 'Game HUD — gap: really', 'taxonomy', 'hud_gap_really', 'Really', 955, true, false),
 ('Football', 'Game HUD — gap: plan', 'taxonomy', 'hud_gap_plan', 'Plan says', 956, true, false),
 ('Football', 'Game HUD — gap: sees', 'taxonomy', 'hud_gap_sees', 'He sees', 957, true, false),
 ('Football', 'Game HUD — gap: doing', 'taxonomy', 'hud_gap_doing', 'Doing', 958, true, false),
 ('Football', 'Game HUD — principle pressure', 'taxonomy', 'hud_p_pressure', 'PRESSURE', 959, true, false),
 ('Football', 'Game HUD — principle cover', 'taxonomy', 'hud_p_cover', 'COVER', 960, true, false),
 ('Football', 'Game HUD — principle balance', 'taxonomy', 'hud_p_balance', 'BALANCE', 961, true, false),
 ('Football', 'Game HUD — principle recovery', 'taxonomy', 'hud_p_recovery', 'RECOVERY', 962, true, false),
 ('Football', 'Game HUD — plan: hold behind the line', 'taxonomy', 'hud_plan_hold', 'HOLD — the ball is behind our line of engagement', 963, true, false),
 ('Football', 'Game HUD — plan: his men', 'taxonomy', 'hud_plan_men', '{p} — keep {men} in my shadow', 964, true, false),
 ('Football', 'Game HUD — gap ok', 'taxonomy', 'hud_gap_ok', '✓ doing what the plan says', 965, true, false),
 ('Football', 'Game HUD — gap misread', 'taxonomy', 'hud_gap_misread', '⚠ misread — he sees "{sees}", really it is {really}', 966, true, false),
 ('Football', 'Game HUD — gap other', 'taxonomy', 'hud_gap_other', '⚠ read it right, did something else', 967, true, false),
 ('Football', 'Game HUD — shadow hidden', 'taxonomy', 'hud_shadow_hidden', 'hidden', 968, true, false),
 ('Football', 'Game HUD — shadow open', 'taxonomy', 'hud_shadow_open', 'open', 969, true, false);
COMMIT;
