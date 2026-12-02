-- 5275 — 🗻 Every country on the spinning pyramid, and the NCAA as a side of the USA's (owner 12/02: "why are we not
-- listing clubs/teams like we do for usa in other country pyramids?" · "we know it will be big for like england but
-- taht is the point and that is why we made it 3d etc" · "same with ncaa. also show ncaa in the us pyranid with lavel
-- (NOT AFFILIATED WITH US SOCCER").
--   Another country opens on its 3D pyramid: every league on its level as a table of its clubs, men on the face,
--   women on the back; Levels (the 2D stack) and Clubs (the list) stay as pills.
--   The NCAA is side 6 of the USA soccer pyramid (Division I on level 4, II on 5, III on 6), each conference a table of
--   its schools, its header saying it isn't under US Soccer. #pyramid/ncaa opens the USA pyramid on that side.
BEGIN;
UPDATE message_templates SET body = '1 3 0 4 2 5 6' WHERE kind = 'apsl_pyramid' AND tier = 'shape_side_order' AND body = '1 3 0 4 2 5';

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'APSL pyramid', v.label, 'apsl_pyramid', v.tier, v.body, true, v.sort_order
  FROM (VALUES
    ('Pyramid — the NCAA''s side on the 3D pyramid (rail button, link #pyramid/ncaa)', 'shape_side_6', 'NCAA', 522),
    ('Pyramid — the NCAA side''s header', 'shape_ncaa_header', 'NCAA · NOT AFFILIATED WITH US SOCCER · {clubs} schools · {levels} levels', 523),
    ('Pyramid — 3D pill (another country)', 'world_3d_pill', '🗻 Pyramid', 524),
    ('Pyramid — 2D levels pill (another country)', 'world_levels_pill', 'Levels', 525),
    ('Pyramid — the crown over another country''s pyramid', 'world_crown', '{country} pyramid · {levels} levels · {leagues} leagues · {clubs} clubs', 526),
    ('Pyramid — a side''s header on another country''s pyramid', 'world_side_header', '{side} · {leagues} leagues · {clubs} clubs · {levels} levels', 527),
    ('Pyramid — rail hint on another country''s pyramid', 'world_hint_3d', 'Pick Men or Women, then a level · drag to turn · scroll or pinch to zoom · tap a level to fly to it', 528)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = v.tier);
COMMIT;
