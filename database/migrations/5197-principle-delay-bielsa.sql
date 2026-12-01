-- 5197: 📜 Delay: Bielsa does it too (owner 11/30: "incorrect. bielsa has this delay in there. don't press a 1v2").
-- From Marcelo Bielsa: Thirteen Steps to the Premier League (game_sources 483), read from coaching_book_patterns:
-- p.107 2v2 after a loss — the free centre back holds central, delays, then wins it (same); p.8 always +1 on the back
-- line (overlaps); p.149 tactical foul to slow the counter while team-mates recover (overlaps); p.24 on a loss find
-- your man, else cut the lane and delay progression (overlaps).  Re-runnable.
BEGIN;
DELETE FROM game_source_principles WHERE source_id = 483 AND term IN (
 '2v2 after a loss: the free centre back holds central, delays, then wins it',
 'Plus-one on the back line: never give up the spare man',
 'Tactical foul to slow the counter while team-mates recover',
 'On a loss: find your man, else cut the lane and delay progression');
WITH t(term, level, locator, rel) AS (VALUES
 ('2v2 after a loss: the free centre back holds central, delays, then wins it', 'sub', 'p.107', 'same'),
 ('Plus-one on the back line: never give up the spare man',                     'sub', 'p.8',   'overlaps'),
 ('Tactical foul to slow the counter while team-mates recover',                 'sub', 'p.149', 'overlaps'),
 ('On a loss: find your man, else cut the lane and delay progression',          'sub', 'p.24',  'overlaps')
), ins AS (
  INSERT INTO game_source_principles (source_id, term, lang, level, side, locator, verified)
  SELECT 483, term, 'en', level, 'defend', locator, true FROM t RETURNING id, term
)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT ins.id, p.id, t.rel FROM ins JOIN t ON t.term = ins.term JOIN game_play_principles p ON p.code = 'delay';
COMMIT;
