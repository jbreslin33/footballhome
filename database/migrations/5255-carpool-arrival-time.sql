-- 5255: when the car gets there — owner 2026-12-05: "do we show the arrival
-- time for each player depending on stop they choose to use?" → "yes".
-- A car there arrives once for everyone in it: fh_event_departures.arrive_at
-- on the carpool row = the last stop's time + its drive to the field (OSRM ×
-- traffic factor, rounded up to 5 min), refreshed by the backend whenever a
-- stop or a time changes (CarpoolController updateArrival).  A car home's
-- drop-off times are already per stop.  The card heads-up carries it.

BEGIN;

ALTER TABLE fh_event_departures ADD COLUMN IF NOT EXISTS arrive_at timestamptz;
COMMENT ON COLUMN fh_event_departures.arrive_at IS
  'mig 5255: carpool row of a car there — about when it gets to the field (last stop + drive). NULL = no estimate.';

CREATE OR REPLACE FUNCTION fh_event_carpool_summary(p_fh_event_id bigint, p_viewer integer)
RETURNS json LANGUAGE sql STABLE AS $$
  SELECT COALESCE(json_agg(c ORDER BY c.direction DESC, c.first_at, c.id), '[]'::json) FROM (
    SELECT h.id, h.seats, h.direction,
           to_char(h.arrive_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM') AS arrive,
           (SELECT min(x.depart_at) FROM fh_event_departures x
             WHERE (x.id = h.id OR x.stop_of = h.id) AND x.cancelled_at IS NULL) AS first_at,
           COALESCE(dp.first_name, '') AS driver_first,
           NULLIF(trim(COALESCE(dp.first_name,'') || ' ' || COALESCE(dp.last_name,'')), '') AS driver,
           (h.driver_person_id = p_viewer) AS i_drive,
           (SELECT count(*) FROM fh_event_departure_signups s JOIN fh_event_departures x ON x.id = s.departure_id
             WHERE (x.id = h.id OR x.stop_of = h.id) AND x.cancelled_at IS NULL
               AND s.left_at IS NULL AND s.role = 'rider') AS passengers,
           (SELECT json_agg(json_build_object(
                      'place', x.place,
                      'time',  to_char(x.depart_at AT TIME ZONE 'America/New_York', 'FMHH12:MI AM'),
                      'names', (SELECT COALESCE(json_agg(p.first_name || COALESCE(' ' || left(p.last_name, 1) || '.', '') ORDER BY s.created_at), '[]'::json)
                                  FROM fh_event_departure_signups s JOIN persons p ON p.id = s.person_id
                                 WHERE s.departure_id = x.id AND s.left_at IS NULL AND s.role = 'rider'),
                      'mine',  (SELECT COALESCE(json_agg(p.first_name), '[]'::json)
                                  FROM fh_event_departure_signups s JOIN persons p ON p.id = s.person_id
                                 WHERE s.departure_id = x.id AND s.left_at IS NULL AND s.role = 'rider'
                                   AND (s.person_id = p_viewer OR COALESCE(fh_is_guardian(p_viewer, s.person_id), false))))
                    ORDER BY (x.stop_of IS NOT NULL), x.depart_at, x.id)
              FROM fh_event_departures x
             WHERE (x.id = h.id OR x.stop_of = h.id) AND x.cancelled_at IS NULL) AS stops
      FROM fh_event_departures h
      LEFT JOIN persons dp ON dp.id = h.driver_person_id
     WHERE h.fh_event_id = p_fh_event_id AND h.stop_of IS NULL AND h.cancelled_at IS NULL
  ) c
$$;

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Carpool', v.label, 'carpool', v.tier, NULL, v.body, v.sort_order, true, true, false
  FROM (VALUES
    ('Car card — gets there ({time})', 'car_arrive', '🏁 Gets there about {time}', 350),
    ('Rider line — there, with pickup + arrival ({driver}, {place}, {time}, {arrive})', 'you_ride_arrive', '✓ You''re riding with {driver} — picked up {time} at {place}, there about {arrive}', 351),
    ('Rider line — kid, there ({name}, {driver}, {place}, {time}, {arrive})', 'kid_ride_arrive', '✓ {name} rides with {driver} — picked up {time} at {place}, there about {arrive}', 352),
    ('Rider line — home, drop-off ({driver}, {place}, {time})', 'home_you_drop', '✓ You''re riding home with {driver} — dropped at {place} about {time}', 353),
    ('Rider line — kid, home drop-off ({name}, {driver}, {place}, {time})', 'home_kid_drop', '✓ {name} rides home with {driver} — dropped at {place} about {time}', 354),
    ('Card heads-up — arrival ({time})', 'card_arrive', '→ there {time}', 355)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'carpool' AND m.tier = v.tier);

COMMIT;
