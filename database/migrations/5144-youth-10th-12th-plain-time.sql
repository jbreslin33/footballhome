-- 5144 — 10th–12th grade line on the youth schedule: just the time (owner 2026-11-30 "for 10th etc
-- just leave it as 7 to 830pm dont mention men or women etc" + "don't mention tue thurs or sat" +
-- "it will just confuse them"). Was mig 5102's "train with our Men's & Women's Clubs: Tuesday–Friday
-- 7:00–8:30pm, Saturday 11:00am–12:30pm". Site-wide program copy: the school flyer, site and lead
-- emails all read this row.
BEGIN;
UPDATE message_templates
   SET body = replace(body,
       '10th through 12th grade (U16–U19) — train with our Men''s & Women''s Clubs: Tuesday–Friday 7:00–8:30pm, Saturday 11:00am–12:30pm',
       '10th through 12th grade (U16–U19) — 7:00–8:30pm')
 WHERE kind = 'program_schedule' AND tier = 'youth';
COMMIT;
