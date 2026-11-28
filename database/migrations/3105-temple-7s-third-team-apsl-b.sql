-- 3105 (2026-11-28): Temple 7v7 — a third team, APSL Temple B; the budget counts 3.
--
-- Owner: "i am almost tempted to enter 3 teams" … "a, b and c" … "then i
-- can always send guys to more than 1 game" … "its that to simulate apsl,
-- liga 1 that is 11v11 we really need 3 7v7 teams".
-- Two 11-a-side squads are about three 7-a-side ones:
--   APSL Temple A (959, was APSL Temple)  — level A
--   APSL Temple B (new, empty)            — level B, between the two
--   Liga 1 Temple (974)                   — level C
-- B is set up like the other two (mig 3102): 7-a-side men's internal squad,
-- no league list, no tuition card, no season tags, no squad cap.  It starts
-- empty for the owner to fill.  Same visibility: roster members see their
-- team's games, and anyone on another men's team can be called up.
-- Budget entry 34 goes to team_count 3: ($829 entry + 5 × $30 refs) × 3 = $2,937.

BEGIN;

UPDATE teams SET name = 'Lighthouse Mens Club APSL Temple A', slug = 'lighthouse-mens-club-apsl-temple-a',
       label = '7️⃣ APSL Temple A', short_label = 'APSL Temple A', updated_at = now()
 WHERE id = 959;

UPDATE teams SET board_sort_order = 13, updated_at = now() WHERE slug = 'lighthouse-mens-club-liga-1-temple';

INSERT INTO teams (club_id, name, slug, gender_category, roster_source, label, short_label, color,
                   is_active, club_section_id, field_size, board_sort_order, league_roster, on_tuition_card)
SELECT 134, 'Lighthouse Mens Club APSL Temple B', 'lighthouse-mens-club-apsl-temple-b', 'mens', 'direct',
       '7️⃣ APSL Temple B', 'APSL Temple B', '#ca8a04', true, 1, 7, 12, false, false
 WHERE NOT EXISTS (SELECT 1 FROM teams WHERE slug = 'lighthouse-mens-club-apsl-temple-b');

UPDATE team_season_entries
   SET team_count = 3, note = 'Winter 2027 — APSL Temple A, APSL Temple B, Liga 1 Temple (C)'
 WHERE id = 34 AND team_id = 959;

INSERT INTO schema_migrations (filename) VALUES ('3105-temple-7s-third-team-apsl-b.sql') ON CONFLICT DO NOTHING;
COMMIT;
