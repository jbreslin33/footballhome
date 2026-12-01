-- 5232 — 👧 ❄️ U14 Girls Travel Winter (team 978) takes the LA Girl's Club 1898 Soccer Membership (5039357), the
-- same way the boys' winter teams take their section's membership (team_membership_requirements, mig 1392).
-- Owner 12/01: "this way they are in the membership section?" · "for girls?" — plan is a $1 LA registration in
-- the girls' membership, then a $69 bill.
BEGIN;
INSERT INTO team_membership_requirements (team_id, la_program_id)
SELECT t.id, 5039357 FROM teams t WHERE t.name = 'U14 Girls Travel Winter' AND t.is_active
ON CONFLICT DO NOTHING;
INSERT INTO schema_migrations (filename) VALUES ('5232-u14-girls-membership-requirement.sql') ON CONFLICT DO NOTHING;
COMMIT;
