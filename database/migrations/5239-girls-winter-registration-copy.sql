-- 5239 — ❄️ Girls winter registration message: the owner's own words (12/01, pasted). U12/U13/U14 girls,
-- $75 for the winter, "we will send players links to team app". The link stays {form:la_girls_winter_registration}
-- (club_forms, mig 5235), filled at send time.
BEGIN;
UPDATE message_templates
   SET subject = 'Lighthouse Girls U12/U13/U14 — winter registration',
       body = $b$Hi! Here's the registration for the Lighthouse Girls U12/U13/U14 winter team (Philadelphia Parks & Rec indoor league, January to March). $75 covers the whole winter: league, refs and her kit.

{form:la_girls_winter_registration}

Once that's done we will send players links to team app. Thanks!

— Lighthouse Soccer$b$,
       updated_at = now()
 WHERE kind = 'registration' AND label = '❄️ U14 Girls winter registration';
INSERT INTO schema_migrations (filename) VALUES ('5239-girls-winter-registration-copy.sql') ON CONFLICT DO NOTHING;
COMMIT;
