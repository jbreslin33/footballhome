-- 5238 — 📰 Every-mention clean-up: the Philadelphia Lighthouse for the Blind (also Lehigh Avenue — a different
-- organisation) and lighthouse books from Philadelphia publishers got into the index (mig 5237).
-- load_mentions.py now excludes them too.
BEGIN;
DELETE FROM profile_mentions m
 USING profiles p
 WHERE p.id = m.profile_id AND p.slug = 'lighthouse' AND m.clipping_id IS NULL
   AND m.snippet ~* '(for|of) the blind|association for the blind|fresnel|lighthouses|light-?keeper|coast guard|publishers';
INSERT INTO schema_migrations (filename) VALUES ('5238-lighthouse-mentions-drop-blind.sql') ON CONFLICT DO NOTHING;
COMMIT;
