-- 🥁 The supporters' LeagueApps page (James 11/30: the free pickup programme duplicated →
-- http://lighthouse1893.leagueapps.com/leagues/soccer-(outdoor)/5246540-lighthouse-supporters-group-membership).
-- Category 'supporters', variant 'active' so the public registration links (ad CTA, #leads messages) serve it;
-- is_membership FALSE (mig 4153): the LA sync pulls its registrants for contacts and person linking only —
-- never a player, member, dues, roster or welcome.  Stored https.
BEGIN;
ALTER TABLE leagueapps_programs DROP CONSTRAINT leagueapps_programs_category_check;
ALTER TABLE leagueapps_programs ADD CONSTRAINT leagueapps_programs_category_check
  CHECK (category = ANY (ARRAY['men', 'women', 'boys', 'girls', 'supporters']));
INSERT INTO leagueapps_programs (category, variant, program_id, program_name, registration_url, is_membership)
VALUES ('supporters', 'active', 5246540, 'Lighthouse Supporters Group Membership',
        'https://lighthouse1893.leagueapps.com/leagues/soccer-(outdoor)/5246540-lighthouse-supporters-group-membership', false);
COMMIT;
