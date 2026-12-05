-- 5253: carpool stops on the way — owner 2026-12-05: "we need for me and
-- others to allow for 'stops' on the way. e.g. always from house or from
-- house then lh sports, or lh communtiy. but also add a custom spot" →
-- "yes 804 east Girard is my house so don't list 2x" / "communty center is
-- 141 someerset".
--
--  * The club spots say what people call them: Lighthouse Sports Complex
--    (Erie Ave field) and Lighthouse Community Center (141 W Somerset St).
--  * "804 East Girard" was the owner's house typed in as a club spot (mig
--    1377); every driver now gets their own 🏠 My house, so it is retired
--    (is_active = false, never deleted — old ride plans point at it).
--  * carpool_spots.owner_person_id: NULL = a club spot everyone sees; set =
--    a driver's own saved place ("⭐ Save this place"), seen only by them.
--    Coaches / admins may save a place for everyone.
--  * The create form opens on the driver's last route (their latest car
--    there: its stops in order) — derived, no table.

BEGIN;

ALTER TABLE carpool_spots ADD COLUMN IF NOT EXISTS owner_person_id integer REFERENCES persons(id) ON DELETE CASCADE;
COMMENT ON COLUMN carpool_spots.owner_person_id IS
  'mig 5253: NULL = club spot for every driver; set = that driver''s own saved place, shown only to them.';

UPDATE carpool_spots SET is_active = false WHERE name = '804 East Girard' AND is_active;

UPDATE carpool_spots SET name = 'Lighthouse Sports Complex' WHERE name = 'Lighthouse Field';

INSERT INTO carpool_spots (name, address, latitude, longitude, is_active, sort_order)
SELECT 'Lighthouse Community Center', '141 W Somerset St, Philadelphia, PA 19133', 39.9928816, -75.1318258, true, 15
 WHERE NOT EXISTS (SELECT 1 FROM carpool_spots WHERE name = 'Lighthouse Community Center');

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Carpool', v.label, 'carpool', v.tier, NULL, v.body, v.sort_order, true, true, false
  FROM (VALUES
    ('Create — add a stop on the way', 'stop_add_way', '＋ Add a stop on the way', 340),
    ('Create — remove a stop row', 'stop_remove_row', '✕', 341),
    ('Create — stop row label ({n})', 'stop_row_label', 'Stop {n}', 342),
    ('Create — route preview arrival ({time}, {buffer})', 'route_arrive', 'there {time} ({buffer} min early)', 343),
    ('Save place — mine', 'save_mine', '⭐ Save this place for me', 344),
    ('Save place — everyone (staff)', 'save_all', '⭐ Save for every driver', 345),
    ('Save place — name placeholder', 'save_name_ph', 'Name it (e.g. Grandma''s)', 346),
    ('Leaving from — my saved place ({name})', 'from_mine', '⭐ {name}', 347)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'carpool' AND m.tier = v.tier);

COMMIT;
