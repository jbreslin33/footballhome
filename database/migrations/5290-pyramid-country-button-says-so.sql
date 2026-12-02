-- 5290 — 🗻 The 🌍 country picker says what it is (owner 12/02: "it starts with us pyrmind and htere is now way out of
-- it. to the other countriuds"). The picker was there as a small "🌍 United States ▾"; now a blue button
-- "🌍 Country: United States ▾" (style in pyramid-world-view.js).
BEGIN;
UPDATE message_templates SET body = '🌍 Country: {country} ▾'
 WHERE kind = 'apsl_pyramid' AND tier = 'world_pick' AND body = '🌍 {country} ▾';
COMMIT;
