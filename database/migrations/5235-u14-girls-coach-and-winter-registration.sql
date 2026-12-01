-- 5235 — 👧 ❄️ U14 Girls Travel Winter (team 978): coach Ashlie Nottingham + the winter registration link to send.
-- Owner 12/01: "Ashlie Nottingham is coach" · "so set her up as coach" · "i should be able to send her link for fh
-- and the registratino link for her to get the girls to register" · "this should not be public but rather i should
-- be able to text it to contacts etc".
--   • Ashlie: new person + coach, HEAD coach of 978, and head coach on the PPR Indoor 2027 entry (U14 F row).
--     Her phone is loaded into person_phones straight in the DB, never in a migration file (contacts rule).
--   • Link: club_forms la_girls_winter_registration = LA program 5247977 "Lighthouse Girls Club 1898 Soccer
--     Membership - Winter 2027" ($70, PPR Indoor season; girls are then moved into the regular girls' membership
--     with next bill April). Only inside messages — not in leagueapps_programs, so no public page serves it.
--   • Message: ❄️ U14 Girls winter registration in every youth 📇 Contact popup (message_templates kind
--     'registration', Youth Travel, next to ⚽ Girls registration). Her card's popup already has 🔗 Sign-in link
--     (her Football Home link).
BEGIN;

INSERT INTO club_forms (club_id, code, label, url)
SELECT 134, 'la_girls_winter_registration', 'LeagueApps — Girls Club winter 2027 registration (U14 girls, PPR Indoor)',
       'https://lighthouse1893.leagueapps.com/leagues/soccer/5247977-lighthouse-girls-club-1898-soccer-membership---winter-2027'
 WHERE NOT EXISTS (SELECT 1 FROM club_forms WHERE club_id = 134 AND code = 'la_girls_winter_registration');

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order)
SELECT 'Youth Travel', '❄️ U14 Girls winter registration', 'registration', 'card',
       'Lighthouse Girls U14 — winter registration',
       $b$Hi! Here's the registration for the Lighthouse Girls U14 winter team (Philadelphia Parks & Rec indoor league, January to March). $70 covers the whole winter: league, refs and her kit.

{form:la_girls_winter_registration}

Once that's done she'll see her games on Football Home. Thanks!

— Lighthouse Soccer$b$, 12
 WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'registration' AND label = '❄️ U14 Girls winter registration');

-- Ashlie Nottingham, head coach
INSERT INTO persons (first_name, last_name)
SELECT 'Ashlie', 'Nottingham'
 WHERE NOT EXISTS (SELECT 1 FROM persons WHERE first_name = 'Ashlie' AND last_name = 'Nottingham');

INSERT INTO coaches (person_id)
SELECT p.id FROM persons p
 WHERE p.first_name = 'Ashlie' AND p.last_name = 'Nottingham'
   AND NOT EXISTS (SELECT 1 FROM coaches c WHERE c.person_id = p.id);

INSERT INTO team_coaches (team_id, coach_id, coach_role_id)
SELECT t.id, c.id, (SELECT id FROM coach_roles WHERE name = 'head')
  FROM coaches c
  JOIN persons p ON p.id = c.person_id AND p.first_name = 'Ashlie' AND p.last_name = 'Nottingham'
  JOIN teams t ON t.name = 'U14 Girls Travel Winter' AND t.is_active
 WHERE NOT EXISTS (SELECT 1 FROM team_coaches x WHERE x.team_id = t.id AND x.coach_id = c.id AND x.ended_at IS NULL);

UPDATE league_entry_teams et SET coach_person_id = p.id
  FROM persons p, league_entries e
 WHERE p.first_name = 'Ashlie' AND p.last_name = 'Nottingham'
   AND e.id = et.entry_id AND e.season_label = '2027 Indoor'
   AND et.age_group = 'U14' AND et.gender = 'F' AND et.coach_person_id IS NULL;

INSERT INTO schema_migrations (filename) VALUES ('5235-u14-girls-coach-and-winter-registration.sql') ON CONFLICT DO NOTHING;
COMMIT;
