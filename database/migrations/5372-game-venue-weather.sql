-- 5372: the forecast at a game's own field, for the game graphic.
-- Owner 2026-12-04: "put weather on the graphic for games and practices".
--
-- The forecast (mig 1837) is kept per FACILITY (our two Lighthouse sites), so a
-- practice has weather and a game — whose field is a calendar location, no
-- facility — has none.  A game's location text is already geocoded in
-- event_places (gcal-sync → drive-times.js), so the same NWS grid read
-- (WeatherSync) now also runs for every geocoded place a game in the next
-- 8 days is played at, into place_weather_hours, zoned the same way
-- (place_weather_zoned).  GET /api/weather lists those games with the
-- facility events, so every chip and the game card read one source.
BEGIN;

CREATE TABLE IF NOT EXISTS place_weather (
  place_id        integer PRIMARY KEY REFERENCES event_places(id) ON DELETE CASCADE,
  heat_category   smallint NOT NULL DEFAULT 2 CHECK (heat_category IN (1, 2, 3)),
  grid_url        text,
  refresh_minutes integer NOT NULL DEFAULT 60,
  last_fetched_at timestamptz,
  last_ok_at      timestamptz,
  last_fetch_note text
);

CREATE TABLE IF NOT EXISTS place_weather_hours (
  place_id     integer NOT NULL REFERENCES event_places(id) ON DELETE CASCADE,
  hour_at      timestamptz NOT NULL,
  temp_f       numeric(5,1),
  feels_f      numeric(5,1),
  wind_chill_f numeric(5,1),
  wbgt_f       numeric(5,1),
  humidity     smallint,
  wind_mph     smallint,
  gust_mph     smallint,
  wind_deg     smallint,
  sky_pct      smallint,
  precip_pct   smallint,
  thunder_pct  smallint,
  rain_in      numeric(5,2),
  snow_in      numeric(5,2),
  ice_in       numeric(5,2),
  weather      text,
  PRIMARY KEY (place_id, hour_at)
);

-- Same zoning as facility_weather_zoned (U.S. Soccer heat by WBGT + category,
-- cold by wind chill), keyed by place.
CREATE OR REPLACE VIEW place_weather_zoned AS
SELECT h.place_id, h.hour_at, h.temp_f, h.feels_f, h.wind_chill_f, h.wbgt_f, h.humidity, h.wind_mph, h.gust_mph,
       h.wind_deg, h.sky_pct, h.precip_pct, h.thunder_pct, h.rain_in, h.snow_in, h.ice_in, h.weather,
       z.heat_level, z.cold_level,
       (SELECT l.code FROM weather_alert_levels l WHERE l.code = ANY (ARRAY[z.heat_level, z.cold_level]) ORDER BY l.rank DESC LIMIT 1) AS level,
       CASE WHEN (SELECT rank FROM weather_alert_levels WHERE code = z.cold_level)
               > COALESCE((SELECT rank FROM weather_alert_levels WHERE code = z.heat_level)::integer, 0)
            THEN 'cold' ELSE 'heat' END AS level_for
  FROM place_weather_hours h
  JOIN place_weather pw ON pw.place_id = h.place_id
 CROSS JOIN LATERAL (SELECT fh_weather_heat_level(pw.heat_category, h.wbgt_f) AS heat_level,
                            fh_weather_cold_level(COALESCE(h.wind_chill_f, h.temp_f)) AS cold_level) z;

-- Each game (no facility) in the forecast window → its geocoded place.
CREATE OR REPLACE VIEW fh_event_weather_places AS
SELECT e.id AS fh_event_id, ep.id AS place_id
  FROM fh_events e
  JOIN gcal_events g ON g.id = e.gcal_event_id AND g.deleted_at IS NULL AND g.status IS DISTINCT FROM 'cancelled'
  JOIN event_places ep ON ep.location = BTRIM(g.location) AND ep.latitude IS NOT NULL AND ep.longitude IS NOT NULL
 WHERE e.kind = 'match' AND e.facility_id IS NULL
   AND COALESCE(e.start_at, g.starts_at) >= now() - interval '3 hours'
   AND COALESCE(e.start_at, g.starts_at) <  now() + interval '8 days';

-- Places due a read: a game there soon, and never read or read too long ago.
CREATE OR REPLACE FUNCTION fh_place_weather_due(p_force boolean)
RETURNS TABLE (place_id integer, latitude double precision, longitude double precision, grid_url text)
LANGUAGE sql STABLE AS $$
  SELECT ep.id, ep.latitude::double precision, ep.longitude::double precision, COALESCE(pw.grid_url, '')
    FROM event_places ep
    LEFT JOIN place_weather pw ON pw.place_id = ep.id
   WHERE ep.id IN (SELECT place_id FROM fh_event_weather_places)
     AND (p_force OR pw.last_fetched_at IS NULL
          OR pw.last_fetched_at < now() - make_interval(mins => pw.refresh_minutes))
   ORDER BY ep.id
$$;

CREATE OR REPLACE FUNCTION fh_place_weather_stamp(p_place integer, p_note text)
RETURNS void LANGUAGE sql AS $$
  INSERT INTO place_weather (place_id, last_fetched_at, last_fetch_note) VALUES (p_place, now(), p_note)
  ON CONFLICT (place_id) DO UPDATE SET last_fetched_at = now(), last_fetch_note = EXCLUDED.last_fetch_note
$$;

CREATE OR REPLACE FUNCTION fh_place_weather_load(p_place integer, p_grid_url text, p_hours jsonb)
RETURNS integer LANGUAGE plpgsql AS $$
DECLARE n integer;
BEGIN
  INSERT INTO place_weather (place_id) VALUES (p_place) ON CONFLICT (place_id) DO NOTHING;
  DELETE FROM place_weather_hours
   WHERE place_id = p_place
     AND (hour_at >= (SELECT min((x->>'at')::timestamptz) FROM jsonb_array_elements(p_hours) x) OR hour_at < now() - interval '2 days');
  INSERT INTO place_weather_hours
  SELECT p_place, (x->>'at')::timestamptz, (x->>'temp_f')::numeric, (x->>'feels_f')::numeric, (x->>'wind_chill_f')::numeric,
         (x->>'wbgt_f')::numeric, round((x->>'humidity')::numeric), round((x->>'wind_mph')::numeric), round((x->>'gust_mph')::numeric),
         round((x->>'wind_deg')::numeric), round((x->>'sky_pct')::numeric), round((x->>'precip_pct')::numeric), round((x->>'thunder_pct')::numeric),
         (x->>'rain_in')::numeric, (x->>'snow_in')::numeric, (x->>'ice_in')::numeric, NULLIF(x->>'weather', '')
    FROM jsonb_array_elements(p_hours) x
  ON CONFLICT (place_id, hour_at) DO NOTHING;
  GET DIAGNOSTICS n = ROW_COUNT;
  UPDATE place_weather SET grid_url = p_grid_url, last_fetched_at = now(), last_ok_at = now(), last_fetch_note = NULL WHERE place_id = p_place;
  RETURN n;
END $$;

GRANT SELECT, INSERT, UPDATE, DELETE ON place_weather, place_weather_hours TO footballhome_user;
GRANT SELECT ON place_weather_zoned, fh_event_weather_places TO footballhome_user;

COMMIT;
