-- 5252: 🏠 rides HOME + one-tap "I need a ride" + carpool times worked out
-- for the driver.  Owner 2026-12-05: "we need the carpool functionality on
-- the game center … and practice center" / "guys for practice need rides
-- home … and rides back on games … so we need a simple system" / "i need an
-- easy way to set the carpool it should default to how long it takes from
-- my house … and give 30 minutes buffer for meeting time … yes use that and
-- then allow edit after" / "also do same for carpool from lighthouse
-- compute from there" / "factor the stops. my house, lh, game".
--
--  * fh_event_departures.direction: 'there' (to the event, as before) or
--    'home' (leaves the field after the event; its stops are drop-offs).
--    A person may ride one car there AND one car home, so the one-live-
--    signup rule is per direction now (signups carry the direction).
--  * fh_event_ride_needs: a player (or parent for a kid) taps "🙋 I need a
--    ride there / home" — no form; drivers see the names and add them.
--    Joining a car in that direction closes the need.  Cancel, never delete.
--  * carpool_policies.leave_buffer_minutes = 30: a car to the event leaves
--    so it is at the meeting time (arrival_at, else start) this many minutes
--    early, after the drive (OSRM × traffic factor).  Stops chain in the
--    order the car was built: house → Lighthouse → game.
--  * carpool_geocode_cache: typed "Leaving from" addresses → a point, asked
--    of Nominatim once.
--  * fh_event_departures.time_auto: the times were worked out (true) or
--    typed by the driver (false) — adding a stop re-works an auto car only.

BEGIN;

ALTER TABLE fh_event_departures ADD COLUMN IF NOT EXISTS direction text NOT NULL DEFAULT 'there'
    CHECK (direction IN ('there', 'home'));
ALTER TABLE fh_event_departures ADD COLUMN IF NOT EXISTS time_auto boolean NOT NULL DEFAULT false;
COMMENT ON COLUMN fh_event_departures.direction IS
  'mig 5252: there = to the event (pickup stops); home = leaves the field after the event (drop-off stops). Stops inherit the carpool''s.';
COMMENT ON COLUMN fh_event_departures.time_auto IS
  'mig 5252: true = the stop times were worked out from drive minutes + carpool_policies buffer; false = the driver typed them.';

ALTER TABLE fh_event_departure_signups ADD COLUMN IF NOT EXISTS direction text NOT NULL DEFAULT 'there'
    CHECK (direction IN ('there', 'home'));
UPDATE fh_event_departure_signups s SET direction = h.direction
  FROM fh_event_departures d JOIN fh_event_departures h ON h.id = COALESCE(d.stop_of, d.id)
 WHERE d.id = s.departure_id AND s.direction <> h.direction;
DROP INDEX IF EXISTS uq_departure_signup_live;
CREATE UNIQUE INDEX IF NOT EXISTS uq_departure_signup_live_dir
    ON fh_event_departure_signups (fh_event_id, person_id, direction) WHERE left_at IS NULL;
COMMENT ON COLUMN fh_event_departure_signups.direction IS
  'mig 5252: the carpool''s direction, copied so one person has at most one live ride there and one home.';

CREATE TABLE IF NOT EXISTS fh_event_ride_needs (
    id                    bigserial PRIMARY KEY,
    fh_event_id           bigint NOT NULL REFERENCES fh_events(id) ON DELETE CASCADE,
    person_id             integer NOT NULL REFERENCES persons(id) ON DELETE CASCADE,
    direction             text NOT NULL CHECK (direction IN ('there', 'home')),
    created_by_person_id  integer REFERENCES persons(id),
    created_at            timestamptz NOT NULL DEFAULT now(),
    closed_at             timestamptz,
    closed_reason         text CHECK (closed_reason IS NULL OR closed_reason IN ('cancelled', 'riding'))
);
CREATE UNIQUE INDEX IF NOT EXISTS uq_ride_need_live
    ON fh_event_ride_needs (fh_event_id, person_id, direction) WHERE closed_at IS NULL;
COMMENT ON TABLE fh_event_ride_needs IS
  'mig 5252: one-tap "I need a ride there / home" per person per event. Closed (never deleted) when cancelled or when they join a car that way.';

CREATE TABLE IF NOT EXISTS carpool_policies (
    id                    smallint PRIMARY KEY DEFAULT 1 CHECK (id = 1),
    leave_buffer_minutes  integer NOT NULL CHECK (leave_buffer_minutes BETWEEN 0 AND 120)
);
INSERT INTO carpool_policies (id, leave_buffer_minutes) VALUES (1, 30) ON CONFLICT (id) DO NOTHING;
COMMENT ON TABLE carpool_policies IS
  'mig 5252: carpool timing knobs. leave_buffer_minutes = how early a car to the event gets there before the meeting time (owner 12/05: 30).';

CREATE TABLE IF NOT EXISTS carpool_geocode_cache (
    address    text PRIMARY KEY,
    latitude   numeric(10,7),
    longitude  numeric(10,7),
    asked_at   timestamptz NOT NULL DEFAULT now()
);
COMMENT ON TABLE carpool_geocode_cache IS
  'mig 5252: a typed carpool address → its point (NULL = Nominatim had no answer). Asked once.';

-- The card heads-up (mig 1105) says which way each car goes.
CREATE OR REPLACE FUNCTION fh_event_carpool_summary(p_fh_event_id bigint, p_viewer integer)
RETURNS json LANGUAGE sql STABLE AS $$
  SELECT COALESCE(json_agg(c ORDER BY c.direction DESC, c.first_at, c.id), '[]'::json) FROM (
    SELECT h.id, h.seats, h.direction,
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

-- Words (kind carpool).
INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Carpool', v.label, 'carpool', v.tier, NULL, v.body, v.sort_order, true, true, false
  FROM (VALUES
    ('Ride there — section title', 'dir_there_title', '🚗 Rides there', 300),
    ('Ride home — section title', 'dir_home_title', '🏠 Rides home', 301),
    ('Ride there — create (you drive)', 'dir_there_create', '＋ I''m driving there', 302),
    ('Ride home — create (you drive)', 'dir_home_create', '＋ I''m driving home after', 303),
    ('Need — button, self, there', 'need_there', '🙋 I need a ride there', 304),
    ('Need — button, self, home', 'need_home', '🙋 I need a ride home', 305),
    ('Need — button, kid, there ({name})', 'need_there_kid', '🙋 {name} needs a ride there', 306),
    ('Need — button, kid, home ({name})', 'need_home_kid', '🙋 {name} needs a ride home', 307),
    ('Need — you asked ({who})', 'need_asked', '✓ {who} asked for a ride', 308),
    ('Need — cancel', 'need_cancel', 'Cancel', 309),
    ('Need — list ({names})', 'need_list', '🙋 Needs a ride: {names}', 310),
    ('Need — driver adds one ({name})', 'need_take', '＋ {name}', 311),
    ('Ride home — car leaves ({place}, {time})', 'home_leaves', 'Leaves {place} after · {time}', 312),
    ('Ride home — drop-off stop ({place}, {time})', 'home_drop', 'Drop-off: {place} · about {time}', 313),
    ('Ride home — join (self) ({driver})', 'home_join', '🙋 Ride home with {driver}', 314),
    ('Ride home — join a drop-off (self) ({driver}, {place})', 'home_join_stop', '🙋 Ride home with {driver} — drop me at {place}', 315),
    ('Ride home — kid joins ({name}, {driver})', 'home_join_kid', '🙋 {name} rides home with {driver}', 316),
    ('Ride home — you ride ({driver})', 'home_you_ride', '✓ You''re riding home with {driver}', 317),
    ('Ride home — add a drop-off', 'home_add_stop', '＋ Add a drop-off', 318),
    ('Ride home — drop-off field label', 'home_to_label', 'Drop-off at', 319),
    ('Auto time — hint ({drive}, {buffer}, {meet})', 'auto_hint', '≈ {drive} min drive + {buffer} min early for the {meet} meeting time', 320),
    ('Auto time — hint, chained stops', 'auto_hint_chain', 'Times worked out from the drives, stop by stop', 321),
    ('Auto time — no estimate', 'auto_none', 'No drive estimate for that address — set the time yourself.', 322),
    ('Auto time — stop time placeholder', 'auto_ph', 'auto', 323),
    ('Auto time — re-work button', 'auto_redo', '⏱ Work out the times again', 324),
    ('Leaving from — my house option ({address})', 'from_home', '🏠 My house — {address}', 325),
    ('Fold title — cars count ({n})', 'fold_cars', '{n} car(s)', 326),
    ('Fold title — needs count ({n})', 'fold_needs', '{n} need a ride', 328),
    ('Card heads-up — ride home prefix', 'card_home', '🏠 home:', 327)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'carpool' AND m.tier = v.tier);

COMMIT;
