-- 5204: every man's tackle from his real record (11/30). A tackle in reach is won at exactly his tackle_success_pct (World's roll,
-- no situation on top) — and it was 60 for every man. Now (GameServer::applyTackles) league 60 + from_record x (his StatsBomb PL
-- 2015/16 tackle success shrunk 20 tackles toward 60 - 60), clamped 20-95; real league 60.2 %. k 1 = his engine roll IS his
-- real rate. Harness (16 matches an arm, 37 men; per-man counts are thin, so pooled by record): real-good tacklers (65 %+) won
-- 61.9 -> 63.8 % of their engine tackles, real-poor (55 %-) 66.1 -> 60.3: gap -4.2 -> +3.5 (the roll's full ~16 is diluted by
-- tackle outcomes outside the roll; +-5). League steady (completion 75.3, tackles 19.3 -> 21.1 a team); goals 2.62 -> 3.22
-- (within the +-0.4 of 16 matches).
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'tackle', 'from_record', 1, 'x', 'his tackle success = 60 + this x (his real tackle success % - 60) (11/30, mig 5204)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
