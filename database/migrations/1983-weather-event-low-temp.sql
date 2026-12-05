-- 1983: event weather chip also shows the lowest temperature during the event.
-- Owner 2026-11-27: "show the lowest temp during the event too".
-- The chip's temperature is the start hour's; this adds the coldest hour from
-- start to end (WeatherController events → min_temp_f), shown when lower.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
VALUES ('Weather', 'Weather — lowest temperature during the event, on an event chip', 'weather', 'low', 'low {t}°', 16, true, true);
COMMIT;
