-- 5228 (2027 Indoor entry, 2026-12-01): PPR Indoor 2027 gets a U14 girls team, set up like the boys.
-- Owner: "so add u14 girls indoor" · "add $200 for league fee" · "$25 per game" · "for refs" · "ppr indoor like boys".
--   • New team ❄️ U14 Girls Travel Winter (Girls section, winter term), cloned from U12 Travel Winter (964):
--     indoor 5v5, roster of 12, travel, off the tuition card. It is the club's first girls team.
--   • Budget (PPR Indoor 2026–27, season 14, Girls scope): $200 entry (league_fees 18 = teams that did not
--     play PPR fall) + $25 a game for refs (league_fees 20) × 10 games, assumed like the boys' U12.
--   • #league-registration: U14 F row on the 2027 Indoor entry, NOT returning (so the club form counts
--     the $200 price), same home court and court times as the U12, coach left blank to fill in on the
--     page. Its own team form and roster items; the check stays last.
BEGIN;

INSERT INTO teams (division_id, club_id, name, is_pool, gender_category, roster_source, label, short_label, color,
                   board_sort_order, mutex_group, is_active, club_section_id, is_travel, lineup_everyone_plays,
                   rsvp_board, games_need_roster, league_roster, not_on_roster_home, max_roster, field_size,
                   matchday_squad_size, age_exact, on_tuition_card)
SELECT t.division_id, t.club_id, 'U14 Girls Travel Winter', t.is_pool, 'girls', t.roster_source,
       '❄️ U14 Girls Travel Winter', '❄️ U14 Girls Travel', '#db2777',
       t.board_sort_order + 2, NULL, true, (SELECT id FROM club_sections WHERE name = 'Girls'), true,
       t.lineup_everyone_plays, t.rsvp_board, true, t.league_roster, false, t.max_roster, t.field_size,
       t.matchday_squad_size, t.age_exact, false
  FROM teams t
 WHERE t.id = 964
   AND NOT EXISTS (SELECT 1 FROM teams x WHERE x.name = 'U14 Girls Travel Winter' AND x.is_active);

CREATE TEMP TABLE g ON COMMIT DROP AS
SELECT id FROM teams WHERE name = 'U14 Girls Travel Winter' AND is_active;

INSERT INTO team_terms (team_id, term, roster_frozen) SELECT id, 'winter', false FROM g ON CONFLICT DO NOTHING;

INSERT INTO gcal_team_aliases (club_alias, team_alias, team_id, notes)
SELECT 'girls', 'u14 girls travel winter', g.id, 'mig 5228' FROM g
 WHERE NOT EXISTS (SELECT 1 FROM gcal_team_aliases a WHERE a.club_alias = 'girls' AND a.team_alias = 'u14 girls travel winter');

-- PPR Indoor 2026–27 division + budget lines
INSERT INTO league_divisions (season_id, name, sort_order)
SELECT 14, 'U14 Girls', 3
 WHERE NOT EXISTS (SELECT 1 FROM league_divisions WHERE season_id = 14 AND name = 'U14 Girls');

INSERT INTO team_season_entries (team_id, season_id, status, note, division_id, budget_from_plan, budget_scope)
SELECT g.id, 14, 'planned', 'Owner 2026-12-01: PPR indoor U14 girls',
       (SELECT id FROM league_divisions WHERE season_id = 14 AND name = 'U14 Girls'), true, 'girls'
  FROM g
ON CONFLICT (team_id, season_id) DO NOTHING;

INSERT INTO team_fee_plans (entry_id, league_fee_id, season_id, quantity, is_assumed, note)
SELECT e.id, v.fee, 14, v.qty, v.assumed, v.note
  FROM team_season_entries e
  JOIN g ON g.id = e.team_id
 CROSS JOIN (VALUES (18, 1.00, false, 'New team price (did not play PPR fall), owner 2026-12-01: $200'),
                    (20, 10.00, true, '10 indoor games, refs $25 a game (owner 2026-12-01)')) v(fee, qty, assumed, note)
 WHERE e.season_id = 14
   AND NOT EXISTS (SELECT 1 FROM team_fee_plans p WHERE p.entry_id = e.id AND p.league_fee_id = v.fee);

-- #league-registration: the 2027 Indoor entry
INSERT INTO league_entry_teams (entry_id, team_id, age_group, gender, team_name, is_returning,
                                home_court, court_availability, prev_age_group, max_roster, sort_order)
SELECT u12.entry_id, g.id, 'U14', 'F', 'Lighthouse Girls Club U14', false,
       u12.home_court, u12.court_availability, 'U14', 12, 2
  FROM league_entry_teams u12
  JOIN league_entries e ON e.id = u12.entry_id AND e.season_label = '2027 Indoor'
 CROSS JOIN g
 WHERE u12.age_group = 'U12'
   AND NOT EXISTS (SELECT 1 FROM league_entry_teams x WHERE x.entry_id = u12.entry_id AND x.age_group = 'U14' AND x.gender = 'F');

INSERT INTO league_entry_items (entry_id, entry_team_id, kind, label, how, template_file_id, sort_order)
SELECT i.entry_id, u14.id, i.kind, replace(i.label, 'U12', 'U14 Girls'), i.how, i.template_file_id, i.sort_order + 4
  FROM league_entry_items i
  JOIN league_entry_teams u12 ON u12.id = i.entry_team_id AND u12.age_group = 'U12'
  JOIN league_entry_teams u14 ON u14.entry_id = u12.entry_id AND u14.age_group = 'U14' AND u14.gender = 'F'
 WHERE NOT EXISTS (SELECT 1 FROM league_entry_items x WHERE x.entry_team_id = u14.id);
-- keep the check last
UPDATE league_entry_items i SET sort_order = 10
  FROM league_entries e WHERE e.id = i.entry_id AND e.season_label = '2027 Indoor' AND i.kind = 'payment';

INSERT INTO schema_migrations (filename) VALUES ('5228-ppr-indoor-u14-girls-team.sql') ON CONFLICT DO NOTHING;
COMMIT;
