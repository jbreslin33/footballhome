-- 5180: owner 11/30 — "i like compactness name instead of concentration. i like pressure instead of delay". The titles change;
-- the old names stay on the card as other names (aka). Codes were already compactness / pressure.
UPDATE game_play_principles SET title = 'Compactness', aka = 'concentration' WHERE code = 'compactness';
UPDATE game_play_principles SET title = 'Pressure', aka = 'delay; the first defender; contención' WHERE code = 'pressure';
