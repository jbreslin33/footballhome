-- 5258 — 🗂 Files page: drop duplicate uploads from the Lighthouse harvest re-upload (owner 12/02
-- "you should then deleted all dups"). Every row deleted here is a byte-identical copy of a row that stays
-- (or one of the two 177-byte empty 1945–1949 harvests, replaced by "(1)"). All originals also live in
-- archive/newspapers-fullres/. Guarded by name + md5 so nothing else can match.
BEGIN;
DELETE FROM club_files f
 USING club_files k
 WHERE f.id IN (78,79,80,81,83,84,85,86,87,88,142,153,155)
   AND k.id NOT IN (78,79,80,81,83,84,85,86,87,88,142,153,155)
   AND k.id <> f.id AND md5(k.bytes) = md5(f.bytes)
   AND regexp_replace(k.original_filename, ' \(\d+\)', '') = regexp_replace(f.original_filename, ' \(\d+\)', '');
DELETE FROM club_files
 WHERE id IN (74,82) AND original_filename = 'lh_lighthouse-boys_1945-1949.json' AND byte_size = 177;
INSERT INTO schema_migrations (filename) VALUES ('5258-files-inbox-dedupe.sql') ON CONFLICT DO NOTHING;
COMMIT;
