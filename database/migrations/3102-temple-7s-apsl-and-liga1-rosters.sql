-- 3102 (2026-11-28): Temple 7v7 winter — two rosters on #teams, APSL Temple and Liga 1 Temple.
--
-- Owner: "put the rosters in the teams and rosters though. so we can start
-- moving guys there. but everyone would be eligible for both right? except
-- like top 8 guys who if they make practice would always be sent to APSL
-- temple. the rest need to be Liga 1 temple and thus eligible for both".
-- Temple runs 3 levels; Lighthouse enters A (APSL Temple) and C (Liga 1 Temple).
--
-- • Team 959 (Lighthouse Temple 7s, mig 1347/1348, archived and off) becomes
--   APSL Temple and comes back on; Liga 1 Temple is created beside it.  Both
--   7-a-side men's internal squads: no league list (Temple takes guests until
--   playoffs), no tuition card, no dues rank, no season tags (shown all year
--   like U23 / Puerto Rico, mig 2251), no squad cap ("until playoffs no one
--   cares").  Rosters start empty — the owner moves guys there.
-- • Eligibility needs nothing new: a roster member sees his own team's games,
--   and Game Center's call-up candidates are every men's team not on the game
--   (fh_event_invite_candidates).  So a Liga 1 Temple player sees the Liga 1
--   Temple game and can be called up to the APSL Temple game (then he sees it
--   too); an APSL Temple player sees only the APSL Temple game.
-- • The budget's Temple 7s entry (entry 34, on 959) is left as it was.

BEGIN;

UPDATE teams
   SET name = 'Lighthouse Mens Club APSL Temple', slug = 'lighthouse-mens-club-apsl-temple',
       label = '7️⃣ APSL Temple', short_label = 'APSL Temple',
       is_active = true, board_archived_at = NULL, board_sort_order = 11,
       field_size = 7, league_roster = false, on_tuition_card = false, updated_at = now()
 WHERE id = 959;

INSERT INTO teams (club_id, name, slug, gender_category, roster_source, label, short_label, color,
                   is_active, club_section_id, field_size, board_sort_order, league_roster, on_tuition_card)
SELECT 134, 'Lighthouse Mens Club Liga 1 Temple', 'lighthouse-mens-club-liga-1-temple', 'mens', 'direct',
       '7️⃣ Liga 1 Temple', 'L1 Temple', '#7c3aed', true, 1, 7, 12, false, false
 WHERE NOT EXISTS (SELECT 1 FROM teams WHERE slug = 'lighthouse-mens-club-liga-1-temple');

INSERT INTO schema_migrations (filename) VALUES ('3102-temple-7s-apsl-and-liga1-rosters.sql') ON CONFLICT DO NOTHING;
COMMIT;
