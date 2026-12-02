-- 5293 — 🗻 Men and women never on one pyramid; the USA's women's pyramid = NWSL · USL · WPSL · UWS · NCAA Women (owner
-- 12/02: "we need for usa 3 womens pyramins lol right? nwsl, usl, and wpsl pro?" · "we also need womens college too" ·
-- "so we prob should not have men and women on same pyranid ever. in any country. so it would be all men, all women,
-- right?").
--   Pills Men · Women on every pyramid (no All; youth later = one more). A country's Women = its own 3D pyramid.
--   USA: world pyramids usa-women-nwsl / -usl / -wpsl / -uws (scripts/pyramid-world/usa_women.py: one per organisation,
--   leagues not started yet kept with their start, "WPSL Pro (2027, pending sanctioning)") and usa-ncaa-women
--   (ncaa.py women: D1 349, D2 239 schools, D3 conferences) replace usa-women. shape_extras lists the extra sides:
--   "<key>:<side>:<section>[:apart]" — the men's NCAA on side 6; the women's in face order (names from the data).
BEGIN;
DELETE FROM world_pyramids WHERE slug = 'usa-women';

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'APSL pyramid', v.label, 'apsl_pyramid', v.tier, v.body, true, v.sort_order
  FROM (VALUES
    ('Pyramid — the USA pyramid''s extra sides: <key>:<side>:<men|women>[:apart] (key = world pyramid usa-<key>; women''s in face order; apart = not US Soccer)',
     'shape_extras', 'ncaa:6:men:apart women-nwsl::women women-usl::women women-wpsl::women women-uws::women ncaa-women::women:apart', 531),
    ('Pyramid — crown over the USA women''s pyramid', 'shape_crown_women', 'American women''s pyramid · {levels} levels · {clubs} clubs · {teams} teams', 532)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = v.tier);

-- the one Women side (mig 5276) is gone: the women's pyramid has its own faces
DELETE FROM message_templates WHERE kind = 'apsl_pyramid' AND tier IN ('shape_side_7', 'world_all');
UPDATE message_templates SET body = '1 3 0 4 2 5 6' WHERE kind = 'apsl_pyramid' AND tier = 'shape_side_order' AND body = '1 3 0 4 2 5 7 6';
COMMIT;
