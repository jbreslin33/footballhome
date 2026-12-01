-- 5213: 📜 Close the passing lanes = a way to do Compactness, not its own card (owner 12/01 "yes" to: "file close the
-- passing lanes as a way to do Compactness"). The goals check (docs/goals-conceded-vs-principles.md) never found it
-- alone — every goal it fits is also Compactness or Cover/Balance, and event data cannot tell an open lane from a big
-- gap. Same shape as the ways to Pressure (mig 5206): the sources' lane terms link to Compactness as part_of, and the
-- definition lists the ways. Their other links stay (Denmark/Bielsa also overlap Interception / Stop their progress).
BEGIN;
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, 'part_of'
  FROM game_source_principles t JOIN game_sources s ON s.id = t.source_id
  CROSS JOIN game_play_principles p
 WHERE p.code = 'compactness'
   AND (s.code, t.term) IN (('fed-denmark', 'Vi lukker boldbaner'),
                            ('fed-wales', 'Defend Against Breaking Lines'),
                            ('book-the-football-philosophy-in-shadows-of-marcelo-bielsa', 'Preventing the key pass'),
                            ('book-the-football-philosophy-in-shadows-of-marcelo-bielsa', 'Preventing assists'))
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = CASE WHEN game_common_principle_links.relation = 'same' THEN 'same' ELSE 'part_of' END;

DO $$ BEGIN
  IF (SELECT count(*) FROM game_common_principle_links l JOIN game_play_principles p ON p.id = l.principle_id
       WHERE p.code = 'compactness' AND l.relation = 'part_of') < 4 THEN RAISE EXCEPTION 'lane terms not linked'; END IF;
END $$;

UPDATE game_play_principles
   SET aka = 'concentration; shift; slide across; basculación; close the passing lanes; deny the key pass; defend against breaking lines',
       definition = 'The team narrows and shortens around the ball and toward our goal, so the space between and behind the lines is small and every pass through it is hard. Ways to be compact: shorten (the lines close up) and narrow (squeeze toward the ball); shift — the whole block slides across with the ball; close the passing lanes — stand in the lines their passes would travel through, so the key pass between or behind our lines is not on.'
 WHERE code = 'compactness';
COMMIT;
