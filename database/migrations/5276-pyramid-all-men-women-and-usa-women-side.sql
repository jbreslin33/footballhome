-- 5276 — 🗻 All / Men / Women on every pyramid, and the USA's women's pyramid as a side of its own (owner 12/02: "we
-- also yes need womens pyramind. so that will work for all countries that have them. on another face of the pyramid or
-- its own" · "it should all both. all, men, women. later we will add youth").
--   Every pyramid: pills All · Men · Women (the sections a pyramid has; youth later = one more). All = both on the one
--   pyramid (men on the face, women on the back; the USA's women on side 7); Men / Women = that one alone.
--   usa-women: filled by scripts/pyramid-world/usa_women.py (NWSL + USL Super League level 1, the national amateur
--   leagues from level 4 beside the men's); its clubs from each league's article (league_clubs.py). #pyramid/women.
BEGIN;
UPDATE message_templates SET body = '1 3 0 4 2 5 7 6' WHERE kind = 'apsl_pyramid' AND tier = 'shape_side_order' AND body = '1 3 0 4 2 5 6';

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'APSL pyramid', v.label, 'apsl_pyramid', v.tier, v.body, true, v.sort_order
  FROM (VALUES
    ('Pyramid — the USA women''s side on the 3D pyramid (rail button, link #pyramid/women)', 'shape_side_7', 'Women', 529),
    ('Pyramid — All pill (men and women together)', 'world_all', 'All', 530)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = v.tier);
COMMIT;
