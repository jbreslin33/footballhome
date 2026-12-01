-- 5227: every keeper's shot-stopping from his real record (12/01). A shot is saved when it comes within his reach for their
-- shot (World: physics.keeper.shot_reach_m 0.9, fitted league-wide to the real 70.4 % saved) — the same for every keeper.
-- Now (GameServer::applySaves) league reach + reach_per_pct cm x (his real save % - 71), his StatsBomb PL 2015/16 standing
-- + diving saves pooled (saved / on target faced), shrunk 40 shots toward 71 %, clamped 30-200 cm: Cech 76.9 % -> 99 cm,
-- Boruc 62.5 % -> 77 cm at 1.5. Harness, 32 matches an arm (~300 shots on target each; per keeper too thin, so pooled):
-- real-good keepers (73.3 %+, real 74.6) v real-poor (71 %-, real 65.6), engine save %:
--   0: 68.8 v 69.1 (gap -0.4) · 1.5: 67.2 v 59.2 (+8.0) · 3: 71.9 v 68.6 (+3.3, noise) · 5: 76.7 v 49.3 (+27.4); real +9.0.
-- League save % 70.3 / 66.8 / 71.1 / 67.5 (real 71.4) — steady within noise. 1.5 = the real gap.
-- Caveat: a real save % is also the shots he faced (no post-shot xG in the open data), so it rates the keeper and his defence.
INSERT INTO game_model_params (owner, code, param, value, unit, note)
VALUES ('physics', 'keeper', 'reach_per_pct', 1.5, 'cm/pt', 'his shot reach = shot_reach_m + this cm x (his real save % - 71) (12/01, mig 5227)')
ON CONFLICT (owner, code, param) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
