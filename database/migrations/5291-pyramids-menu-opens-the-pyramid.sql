-- 5291 — 🗻 The Pyramids menu button opens the pyramid (owner 12/02: "somethnig is very wrong. i click on pyrmandsi and
-- it shows mls etc but its really the marketing page for ads"). Mig 1915 made it show its All · MLS · USL … pills on the
-- page you were on (the pyramid hides the bar) — so you saw league pills over the ads page. The leagues are in the
-- pyramid's own 🌍 Country button now (United States → MLS … LfC, mig 5270), so the button just goes there.
BEGIN;
UPDATE message_templates SET body = ''
 WHERE kind = 'main_menu' AND tier = 'pills_first_groups' AND body = 'pyramids';
COMMIT;
