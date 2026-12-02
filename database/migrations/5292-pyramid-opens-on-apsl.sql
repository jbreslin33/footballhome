-- 5292 — 🗻 The pyramid opens on the APSL; every other pyramid from the drop-down on its left (owner 12/02: "pyramid page
-- should defalt to apsl only but it should have on left abilty via rop dow to geto any country").
--   Menu: the 🗻 Pyramids group is one page, APSL (screens apsl-pyramid → #pyramid/apsl). All · MLS · USL · NPSL · UPSL ·
--   LfC menu pages switched off: they are in the 🌍 Country drop-down (United States → All, MLS … LfC, NCAA, Women),
--   beside every country. A bare #pyramid (the to-do's link) opens on the APSL too (apsl-pyramid.js onEnter).
BEGIN;
UPDATE menu_pages SET is_active = false WHERE code IN ('pyramid-all', 'pyramid-mls', 'pyramid-usl', 'pyramid-npsl', 'pyramid-upsl', 'pyramid-lfc');
UPDATE menu_pages SET screens = '{apsl-pyramid}', sort_order = 1 WHERE code = 'pyramid-apsl';
COMMIT;
