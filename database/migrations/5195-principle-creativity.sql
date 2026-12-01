-- 5195: 📜 Improvisation → Creativity, and its hidden sources found (owner 11/30: "i think creativy, improvisation are
-- more prevelant as one thing then we think right now. prob parts of "Finish" are this" · "yes do all").
--   1. Title Creativity; improvisation, flair, surprise, unpredictability, 1v1 as other names.
--   2. The "create" half of Finish terms (create chances / create and finish / situaciones finales) also overlaps here.
--   3. Poland's Kreatywność → same; Tahiti's take-the-initiative and déséquilibrer, France's déséquilibrer → overlaps.
--   4. Books read 11/30 from coaching_book_patterns (58 creativity / improvisation / surprise / disguise patterns in
--      22 books): ten teach it as a principle, not a one-off move — five name it in their principles (same), five
--      build the attack around it (overlaps).  Terms are our paraphrase of the book's heading.  Re-runnable.
BEGIN;
UPDATE game_play_principles
   SET title = 'Creativity',
       aka = 'improvisation; flair; surprise; unpredictability; take him on; 1v1; creatividad; criatividade; 創造性',
       definition = 'With the ball, do what they can''t read: take a man on, disguise the pass, vary the run, try the unexpected. Freedom on top of the structure, most of all in the final third where space is tight.',
       is_not = 'Not ignoring the plan: the structure gets the ball there, creativity finishes the job.'
 WHERE code = 'improvisation';

DELETE FROM game_source_principles
 WHERE source_id IN (446, 484, 473, 483, 485, 107, 480, 476, 491, 492)
   AND term IN ('Attacking principles: penetration, depth, mobility, width, creativity',
                'Five attacking principles: depth, forward, width, mobility, unpredictability',
                'Speed, Power, Penetration, Unpredictability',
                'Structured build-up, freedom to improvise in the final third',
                'Surprise with unfamiliar movements',
                'Opportune, unpredictable final-third passing',
                'An unpredictable attack that uses whatever space is conceded',
                'A creative player beats his man 1v1 at the box',
                'Front three freed from defending to create',
                'Free-role flair player excused from tracking');

WITH t(source_id, term, level, locator, rel) AS (VALUES
 (446, 'Attacking principles: penetration, depth, mobility, width, creativity',      'fundamental', 'p.116', 'same'),
 (484, 'Five attacking principles: depth, forward, width, mobility, unpredictability','fundamental', 'p.49',  'same'),
 (473, 'Speed, Power, Penetration, Unpredictability',                                 'fundamental', 'p.69',  'same'),
 (483, 'Structured build-up, freedom to improvise in the final third',                'sub',         'p.163', 'same'),
 (485, 'Surprise with unfamiliar movements',                                          'sub',         'p.81',  'same'),
 (107, 'Opportune, unpredictable final-third passing',                                'sub',         'p.176', 'overlaps'),
 (480, 'An unpredictable attack that uses whatever space is conceded',                'sub',         'p.13',  'overlaps'),
 (476, 'A creative player beats his man 1v1 at the box',                              'sub',         'p.29',  'overlaps'),
 (491, 'Front three freed from defending to create',                                  'sub',         'p.33',  'overlaps'),
 (492, 'Free-role flair player excused from tracking',                                'sub',         'p.16',  'overlaps')
), ins AS (
  INSERT INTO game_source_principles (source_id, term, lang, level, side, locator, verified)
  SELECT source_id, term, 'en', level, 'attack', locator, true FROM t RETURNING id, source_id, term
)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT ins.id, p.id, t.rel FROM ins JOIN t ON t.source_id = ins.source_id AND t.term = ins.term
  JOIN game_play_principles p ON p.code = 'improvisation';

WITH v(src, term, rel) AS (VALUES
 ('fed-poland',              'Kreatywność oparta na analizie sytuacji boiskowej.', 'same'),
 ('ussf-d-licence',          'Use clever individual and combination play to create and finish goalscoring opportunities', 'overlaps'),
 ('ussf-d-licence',          'Try to play forward into the attacking half through clever individual or combination play', 'overlaps'),
 ('fifa-tcp-intentions',     'Create and finish', 'overlaps'),
 ('club-crystal-palace-academy', 'Create scoring opportunities', 'overlaps'),
 ('fed-republic-of-ireland', 'creating scoring opportunities', 'overlaps'),
 ('fed-south-america',       'Crea situaciones finales', 'overlaps'),
 ('fed-tahiti-ftf-u15-2023', 'Prendre des initiatives', 'overlaps'),
 ('fed-tahiti-ftf-u15-2023', 'Déséquilibrer, finir : fixer et renverser, jeu combiné, joueur lancé', 'overlaps'),
 ('fff',                     'Déséquilibrer', 'overlaps'))
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, v.rel
  FROM v JOIN game_sources s ON s.code = v.src
  JOIN game_source_principles t ON t.source_id = s.id AND t.term = v.term
  JOIN game_play_principles p ON p.code = 'improvisation'
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = EXCLUDED.relation;
COMMIT;
