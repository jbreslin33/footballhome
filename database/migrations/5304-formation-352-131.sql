-- 5304 (2026-12-03) — 3-5-2 (1-3-1).
--
-- Owner: "we are missing in formations for starters_bench 352(131)".
-- Same bowl (mig 1109: 3, 5 6 4, 2; wing backs ON the halfway line on the
-- graphic).  Inside five bottom-up (owner's pick 12/03): the 8 holds alone
-- below the line (like 3-4-3 (1-1-3)'s 8), a row of three 11 10 7 (the 10
-- central), the 9 alone up top (like 3-4-3 (4-1)'s 9).  `code` must match
-- a FIELD_SIZES key in frontend/js/screens/game-center.js.
-- positions_json: mig-296 shirt-number scheme.

SELECT setval('formations_id_seq', (SELECT COALESCE(MAX(id), 1) FROM formations));

INSERT INTO formations (code, name, num_outfield, positions_json, sort_order) VALUES
('3-5-2 (1-3-1)', 'Classic 3-5-2 (1-3-1)', 10, '[{"x": 50, "y": 5, "slot": 1, "label": "GK", "position_id": 1}, {"x": 30, "y": 18, "slot": 2, "label": "CB", "position_id": 5}, {"x": 50, "y": 15, "slot": 3, "label": "CB", "position_id": 6}, {"x": 70, "y": 18, "slot": 4, "label": "CB", "position_id": 4}, {"x": 50, "y": 34, "slot": 5, "label": "CDM", "position_id": 8}, {"x": 6, "y": 46, "slot": 6, "label": "LWB", "position_id": 3}, {"x": 94, "y": 46, "slot": 7, "label": "RWB", "position_id": 2}, {"x": 25, "y": 60, "slot": 8, "label": "LM", "position_id": 11}, {"x": 50, "y": 60, "slot": 9, "label": "CAM", "position_id": 10}, {"x": 75, "y": 60, "slot": 10, "label": "RM", "position_id": 7}, {"x": 50, "y": 80, "slot": 11, "label": "ST", "position_id": 9}]', 26)
ON CONFLICT (code) DO NOTHING;
