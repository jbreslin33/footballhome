-- 3107 (2026-11-28): #teams men's board in rows; Super Cup APSL and Super Cup Liga 1.
--
-- Owner: "i need temple teams straight across 3 cols" … "actually in middle.
-- pr and u23 are bottom" … "then under pr and u23 put super cup APSL, Super
-- Cup Liga 1" … "that is played after pr and u23".
--
-- teams.board_row: which row of the board a column sits on (NULL = 1, the
-- top).  Each row is its own grid on #teams (mens-roster.js), so a row's
-- columns line up straight across, in board_sort_order:
--   1  Unassigned · APSL · APSL Reserves · Liga 1
--   2  APSL Temple A · APSL Temple B · Liga 1 Temple     (winter 7v7)
--   3  Puerto Rico · U23                                 (June–July)
--   4  Super Cup APSL · Super Cup Liga 1                 (after PR / U23)
-- The two Super Cup teams are new 11-a-side men's internal squads, set up
-- like U23 / Puerto Rico (mig 2251): no league list, no tuition card, no
-- season tags, empty rosters for the owner to fill.

BEGIN;

ALTER TABLE teams ADD COLUMN IF NOT EXISTS board_row smallint CHECK (board_row BETWEEN 1 AND 20);
COMMENT ON COLUMN teams.board_row IS
  'Row of the #teams board this column sits on; NULL = 1 (top). Each row is its own grid (mig 3107).';

UPDATE teams SET board_row = 2, updated_at = now()
 WHERE slug IN ('lighthouse-mens-club-apsl-temple-a', 'lighthouse-mens-club-apsl-temple-b', 'lighthouse-mens-club-liga-1-temple');
UPDATE teams SET board_row = 3, updated_at = now()
 WHERE slug IN ('lighthouse-mens-club-puerto-rico', 'lighthouse-mens-club-u23');

INSERT INTO teams (club_id, name, slug, gender_category, roster_source, label, short_label, color,
                   is_active, club_section_id, field_size, board_sort_order, board_row, league_roster, on_tuition_card)
SELECT 134, v.name, v.slug, 'mens', 'direct', v.label, v.short_label, v.color, true, 1, 11, v.bso, 4, false, false
  FROM (VALUES
    ('Lighthouse Mens Club Super Cup APSL',   'lighthouse-mens-club-super-cup-apsl',   '🏆 Super Cup APSL',   'Super Cup APSL', '#b45309', 14),
    ('Lighthouse Mens Club Super Cup Liga 1', 'lighthouse-mens-club-super-cup-liga-1', '🏆 Super Cup Liga 1', 'Super Cup L1',   '#0e7490', 15)
  ) v(name, slug, label, short_label, color, bso)
 WHERE NOT EXISTS (SELECT 1 FROM teams t WHERE t.slug = v.slug);

INSERT INTO schema_migrations (filename) VALUES ('3107-mens-board-rows-and-super-cup.sql') ON CONFLICT DO NOTHING;
COMMIT;
