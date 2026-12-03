-- 5305 (2026-12-03) — 3-5-2 (1-4).
--
-- Owner: "also put in a a 353(14)" · "sorry 352(14)".  Same bowl (mig
-- 1109: 3, 5 6 4, 2; wing backs ON the halfway line on the graphic).
-- Inside five bottom-up (owner's pick 12/03): the 8 holds alone below the
-- line (like 3-5-2 (1-3-1), mig 5304), then a flat four 11 10 9 7 left to
-- right up top (the 10 and 9 the central pair).  `code` must match a
-- FIELD_SIZES key in frontend/js/screens/game-center.js.
-- positions_json: mig-296 shirt-number scheme.

SELECT setval('formations_id_seq', (SELECT COALESCE(MAX(id), 1) FROM formations));

INSERT INTO formations (code, name, num_outfield, positions_json, sort_order) VALUES
('3-5-2 (1-4)', 'Classic 3-5-2 (1-4)', 10, '[{"x": 50, "y": 5, "slot": 1, "label": "GK", "position_id": 1}, {"x": 30, "y": 18, "slot": 2, "label": "CB", "position_id": 5}, {"x": 50, "y": 15, "slot": 3, "label": "CB", "position_id": 6}, {"x": 70, "y": 18, "slot": 4, "label": "CB", "position_id": 4}, {"x": 50, "y": 34, "slot": 5, "label": "CDM", "position_id": 8}, {"x": 6, "y": 46, "slot": 6, "label": "LWB", "position_id": 3}, {"x": 94, "y": 46, "slot": 7, "label": "RWB", "position_id": 2}, {"x": 20, "y": 70, "slot": 8, "label": "LW", "position_id": 11}, {"x": 40, "y": 72, "slot": 9, "label": "ST", "position_id": 10}, {"x": 60, "y": 72, "slot": 10, "label": "ST", "position_id": 9}, {"x": 80, "y": 70, "slot": 11, "label": "RW", "position_id": 7}]', 27)
ON CONFLICT (code) DO NOTHING;
