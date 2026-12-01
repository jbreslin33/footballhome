-- 5240 — ❄️ Girls winter registration message exactly as the owner sent it (12/01: "put the message i sent to you"):
-- mig 5239 had changed "u12" to "U12" — put back. The link is still {form:la_girls_winter_registration}, which fills
-- in to the same URL he pasted.
BEGIN;
UPDATE message_templates
   SET body = $b$Hi! Here's the registration for the Lighthouse Girls u12/U13/U14 winter team (Philadelphia Parks & Rec indoor league, January to March). $75 covers the whole winter: league, refs and her kit.

{form:la_girls_winter_registration}

Once that's done we will send players links to team app. Thanks!

— Lighthouse Soccer$b$,
       updated_at = now()
 WHERE kind = 'registration' AND label = '❄️ U14 Girls winter registration';
INSERT INTO schema_migrations (filename) VALUES ('5240-girls-winter-registration-verbatim.sql') ON CONFLICT DO NOTHING;
COMMIT;
