-- 3109 (2026-11-28): APSL Temple B — four more move up from Liga 1 Temple.
--
-- Owner: "b team: camara, josue david, elegbe, allen".  Same move as mig 3108:
-- the Liga 1 Temple (974) row ends, an APSL Temple B (975) row starts; league
-- teams untouched.  Persons:
--   22269 Moussa Camara · 13458 Josue David · 22255 Daouda Elegbe · 22683 Allen Morfoh II
-- Re-runnable.

BEGIN;

CREATE TEMP TABLE b_more (person_id int PRIMARY KEY) ON COMMIT DROP;
INSERT INTO b_more VALUES (22269), (13458), (22255), (22683);

INSERT INTO team_persons (team_id, person_id, roster_status_id)
SELECT 975, b.person_id, 1 FROM b_more b
 WHERE NOT EXISTS (SELECT 1 FROM team_persons x WHERE x.team_id = 975 AND x.person_id = b.person_id AND x.removed_at IS NULL);

UPDATE team_persons SET removed_at = now(), removed_reason = 'moved to APSL Temple B (mig 3109)'
 WHERE team_id = 974 AND removed_at IS NULL AND person_id IN (SELECT person_id FROM b_more);

INSERT INTO schema_migrations (filename) VALUES ('3109-temple-7s-b-team-four-more.sql') ON CONFLICT DO NOTHING;
COMMIT;
