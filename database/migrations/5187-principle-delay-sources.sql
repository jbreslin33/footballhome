-- 5187: 📜 More sources for Delay (drop until we're one up, then pressure — mig 5186) (owner 11/30: "yes find more
-- sources for delay").  From our own library: the coaching_book_patterns read from the page images (pattern id in
-- each comment), plus three federation/club terms already in the taxonomy that describe the team dropping and
-- regrouping when we lose it.  Terms are our paraphrase of the book's heading.  Re-runnable.
BEGIN;
DELETE FROM game_source_principles
 WHERE source_id IN (107, 128, 142, 446, 447, 452, 454, 456)
   AND term IN ('Nearest man delays, recover in 4 seconds; dropping and delaying come before pressing',
                'Press now, or the first three delay while the rest get back',
                '6-second press, then everyone drops into a block',
                'Lost long ball, nobody to counter-press: don''t press, recover compact, force wide',
                'Switch with time: all drop, then press once the striker is picked up',
                'Press to win, press to win time, then recover and organise',
                'On loss: delay, block the forward pass, force wide while team-mates recover',
                'Outnumbered wide on a loss: don''t step in, drop until the back line has superiority',
                'Three loss situations: press if possible, otherwise buy recovery time',
                'Withdraw: retreat behind the ball, slow the counter',
                'Open ball on a loss: drop and delay');

WITH t(source_id, term, level, locator, rel) AS (VALUES
 (107, 'Nearest man delays, recover in 4 seconds; dropping and delaying come before pressing', 'sub', 'p.214', 'same'),        -- #827
 (107, 'Press now, or the first three delay while the rest get back',                          'sub', 'p.156', 'same'),        -- #789
 (107, '6-second press, then everyone drops into a block',                                     'sub', 'p.97',  'overlaps'),    -- #762
 (128, 'Lost long ball, nobody to counter-press: don''t press, recover compact, force wide',   'sub', 'p.245', 'same'),        -- #276
 (142, 'Switch with time: all drop, then press once the striker is picked up',                 'sub', 'p.186', 'overlaps'),    -- #412
 (446, 'Press to win, press to win time, then recover and organise',                           'operational', 'p.130', 'overlaps'), -- #853
 (447, 'On loss: delay, block the forward pass, force wide while team-mates recover',          'sub', 'p.165', 'same'),        -- #707
 (452, 'Outnumbered wide on a loss: don''t step in, drop until the back line has superiority', 'sub', 'p.216', 'same'),        -- #1355
 (452, 'Three loss situations: press if possible, otherwise buy recovery time',                'operational', 'p.213', 'overlaps'), -- #1352
 (454, 'Withdraw: retreat behind the ball, slow the counter',                                  'sub', 'p.151', 'same'),        -- #1154
 (456, 'Open ball on a loss: drop and delay',                                                  'sub', 'p.174', 'same')         -- #1235
), ins AS (
  INSERT INTO game_source_principles (source_id, term, lang, level, side, locator, verified)
  SELECT source_id, term, 'en', level, 'defend', locator, true FROM t RETURNING id, source_id, term
)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT ins.id, p.id, t.rel
  FROM ins JOIN t ON t.source_id = ins.source_id AND t.term = ins.term
  JOIN game_play_principles p ON p.code = 'delay';

-- Terms already in the taxonomy that describe the team version.
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, v.rel
  FROM (VALUES ('ussf-d-licence', 'If we can''t get the ball back immediately, recover quickly into a defending shape', 'same'),
               ('fed-tanzania', 'regain defensive shape / drop into shape', 'overlaps'),
               ('club-stockport-academy', 'Regroup compact, ready to re-press in the middle third', 'overlaps')) AS v(src, term, rel)
  JOIN game_sources s ON s.code = v.src
  JOIN game_source_principles t ON t.source_id = s.id AND t.term = v.term
  JOIN game_play_principles p ON p.code = 'delay'
ON CONFLICT DO NOTHING;
COMMIT;
