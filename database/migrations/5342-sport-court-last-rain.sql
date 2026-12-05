-- 5342 (2026-12-03) — 🟥🟨🟩 Sport Court: how long since it last rained.
--
-- Owner 12/03: "on events when the event is on the sport court we need it
-- to list the last time it rained along of course rain forecast during the
-- event … if it rained in last 12 hours before event we list rain in red,
-- if 12 to 24 we list in yellow. if 24+ we list in green. because sport
-- court is unplayable if wet".
--
-- Past rain is MEASURED, not forecast: the National Weather Service station
-- nearest the facility (api.weather.gov/stations/<id>/observations — the
-- first station the grid lists; KPNE for Lighthouse). WeatherSync reads it
-- with the forecast; fh_weather_observed_load() does every write.  An hour
-- counts as wet when the station measured rain (precipitationLastHour > 0)
-- or reported rain / drizzle / showers / snow / sleet / thunder (stations
-- often log "Light Rain" with no amount).
--
-- Rain still to come before the event is the forecast's: an hour with an
-- amount (rain, snow, ice), or a chance of precipitation at or above
-- weather_wet_policy.forecast_pop_pct.  Rain during the event = red.
--
-- Which spots care: facility_spots.wet_unplayable (Sport Court).
-- Windows: weather_wet_windows (red under 12 h, yellow under 24 h, green).
BEGIN;

ALTER TABLE facility_spots ADD COLUMN wet_unplayable boolean NOT NULL DEFAULT false;
COMMENT ON COLUMN facility_spots.wet_unplayable IS
  'Unplayable when wet: its events show hours since the last rain, coloured by weather_wet_windows (mig 5342).';
UPDATE facility_spots SET wet_unplayable = true WHERE facility_id = 1 AND name = 'Sport Court';

-- Dry hours before the start → level.  hours_below NULL = everything above.
CREATE TABLE weather_wet_windows (
  level       text PRIMARY KEY REFERENCES weather_alert_levels(code),
  hours_below numeric UNIQUE
);
INSERT INTO weather_wet_windows VALUES ('red', 12), ('yellow', 24), ('green', NULL);

CREATE TABLE weather_wet_policy (
  id               boolean PRIMARY KEY DEFAULT true CHECK (id),
  forecast_pop_pct smallint NOT NULL,     -- a forecast hour at/above this chance counts as wet
  observed_hours   smallint NOT NULL      -- station history read and kept
);
INSERT INTO weather_wet_policy VALUES (true, 50, 72);

ALTER TABLE facility_weather
  ADD COLUMN obs_station text,            -- e.g. KPNE, found once from the grid's station list
  ADD COLUMN obs_ok_at   timestamptz,     -- last good read of the station
  ADD COLUMN obs_note    text;

CREATE TABLE facility_weather_observed (
  facility_id integer NOT NULL REFERENCES facilities(id) ON DELETE CASCADE,
  observed_at timestamptz NOT NULL,
  station     text NOT NULL,
  precip_in   numeric(5,2),               -- precipitation in the hour before; NULL = not reported
  words       text,                       -- the station's description ("Light Rain and Fog/Mist")
  wet         boolean NOT NULL,
  PRIMARY KEY (facility_id, observed_at)
);

-- p_obs = [{at, precip_in, words}].  Upserts; drops readings older than the policy keeps.
CREATE FUNCTION fh_weather_observed_load(p_facility integer, p_station text, p_obs jsonb) RETURNS integer
LANGUAGE plpgsql AS $$
DECLARE n integer;
BEGIN
  INSERT INTO facility_weather_observed (facility_id, observed_at, station, precip_in, words, wet)
  SELECT p_facility, (x->>'at')::timestamptz, p_station, (x->>'precip_in')::numeric, NULLIF(x->>'words', ''),
         COALESCE((x->>'precip_in')::numeric, 0) > 0
           OR COALESCE(x->>'words', '') ~* '(rain|drizzle|shower|snow|sleet|ice pellets|hail|thunder)'
    FROM jsonb_array_elements(p_obs) x
  ON CONFLICT (facility_id, observed_at) DO UPDATE
     SET station = EXCLUDED.station, precip_in = EXCLUDED.precip_in, words = EXCLUDED.words, wet = EXCLUDED.wet;
  GET DIAGNOSTICS n = ROW_COUNT;
  DELETE FROM facility_weather_observed
   WHERE facility_id = p_facility
     AND observed_at < now() - make_interval(hours => (SELECT observed_hours FROM weather_wet_policy));
  UPDATE facility_weather SET obs_station = p_station, obs_ok_at = now(), obs_note = NULL WHERE facility_id = p_facility;
  RETURN n;
END $$;

-- The court's state for an event at p_facility from p_start to p_end:
--   last_wet_at  end of the last wet hour before the start (measured, or forecast)
--   forecast     true when that last wet hour is still to come
--   hours_dry    hours from it to the start
--   rain_during  a wet forecast hour inside the event
--   level        red / yellow / green; NULL when the station has not been read
--                in 3 hours and nothing wet is forecast (unknown, never green)
CREATE OR REPLACE FUNCTION fh_wet_surface(p_facility integer, p_start timestamptz, p_end timestamptz) RETURNS json
LANGUAGE sql STABLE AS $$
  WITH pol AS (SELECT * FROM weather_wet_policy),
  fc AS (                                 -- forecast hours still ahead that look wet
    SELECT h.hour_at FROM facility_weather_hours h, pol
     WHERE h.facility_id = p_facility AND h.hour_at >= date_trunc('hour', now())
       AND (COALESCE(h.rain_in, 0) > 0 OR COALESCE(h.snow_in, 0) > 0 OR COALESCE(h.ice_in, 0) > 0
            OR COALESCE(h.precip_pct, 0) >= pol.forecast_pop_pct)),
  obs AS (SELECT max(o.observed_at) AS at FROM facility_weather_observed o
           WHERE o.facility_id = p_facility AND o.wet AND o.observed_at < LEAST(p_start, now())),
  ahead AS (SELECT CASE WHEN max(hour_at) IS NOT NULL THEN LEAST(max(hour_at) + interval '1 hour', p_start) END AS at   -- LEAST skips NULLs
               FROM fc WHERE hour_at < date_trunc('hour', p_start)),
  during AS (SELECT count(*) > 0 AS yes FROM fc WHERE hour_at >= date_trunc('hour', p_start) AND hour_at < p_end),
  ok AS (SELECT COALESCE(bool_or(obs_ok_at > now() - interval '3 hours'), false) AS yes FROM facility_weather WHERE facility_id = p_facility),
  s AS (SELECT GREATEST(obs.at, ahead.at) AS last_wet, ahead.at IS NOT NULL AND (obs.at IS NULL OR ahead.at > obs.at) AS forecast,
               during.yes AS during, ok.yes AS ok
          FROM obs, ahead, during, ok),
  d AS (SELECT s.*, round(extract(epoch FROM p_start - s.last_wet) / 3600.0, 1) AS hours_dry FROM s)
  SELECT json_build_object(
           'last_wet_at', to_char(d.last_wet AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"'),
           'forecast', d.forecast, 'hours_dry', d.hours_dry, 'rain_during', d.during, 'station_ok', d.ok,
           'kept_hours', (SELECT observed_hours FROM pol),
           'level', CASE
             WHEN d.during THEN (SELECT level FROM weather_wet_windows ORDER BY hours_below NULLS LAST LIMIT 1)
             WHEN d.last_wet IS NULL AND NOT d.ok THEN NULL
             WHEN d.last_wet IS NULL THEN (SELECT level FROM weather_wet_windows WHERE hours_below IS NULL)
             WHEN NOT d.ok AND NOT d.forecast THEN NULL
             ELSE COALESCE((SELECT level FROM weather_wet_windows WHERE hours_below > d.hours_dry ORDER BY hours_below LIMIT 1),
                           (SELECT level FROM weather_wet_windows WHERE hours_below IS NULL)) END)
    FROM d
$$;

-- The pill's words (client-built; {spot}, {ago}, {days}, {red}, {yellow}).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
  ('Weather', 'Weather — wet-surface pill: rain forecast during the event', 'weather', 'wet_during', '{spot}: rain during', 17, true, true),
  ('Weather', 'Weather — wet-surface pill: last measured rain before the start', 'weather', 'wet_last', '{spot}: rained {ago} before', 18, true, true),
  ('Weather', 'Weather — wet-surface pill: forecast rain before the start', 'weather', 'wet_last_forecast', '{spot}: rain due {ago} before', 19, true, true),
  ('Weather', 'Weather — wet-surface pill: no rain in the station history kept', 'weather', 'wet_dry', '{spot}: dry {days}+ days', 20, true, true),
  ('Weather', 'Weather — wet-surface pill: station not read lately', 'weather', 'wet_unknown', '{spot}: last rain unknown', 21, true, true),
  ('Weather', 'Weather — wet-surface pill tooltip', 'weather', 'wet_tip', '{spot} is unplayable when wet. Red: rain under {red} h before the start or during it · yellow: {red}–{yellow} h · green: {yellow} h+ dry. Past rain measured at NWS station {station}.', 22, true, true);

COMMIT;
