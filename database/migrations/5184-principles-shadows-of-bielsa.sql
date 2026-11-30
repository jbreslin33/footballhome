-- 5184: 📜 The Football Philosophy In Shadows of Marcelo Bielsa (SoccerTutor; game_sources 140, coaching_books 9) —
-- its principles of play linked to the common ground (owner 11/30: "what are the principles of play in the bielsa
-- shadows book" · "yes link them. but did he talk aobut the def ones?"). Read from the page images 11/30:
--   p.34 the five coaching-course principles as a ladder (Penetration, Dispersal (width and depth), Movement,
--        Support, Improvisation); p.35 Bielsa's "Situation to Action Script": 1 Advanced Area Action, 2 spread them
--        horizontally / vertically / draw them into straight lines, 3 switch +2 lanes, 4 retain and play your way out;
--   p.15 the attacking ladder (score, assist, assist the assist, six key spaces);
--   p.35 Food for Thought: no defending principles in the book — the author's suggested opposites: preventing goals,
--        preventing assists, preventing the key pass; winning it back "a byproduct of defending well";
--   scattered defending ideas: counter-press within about 5.5 s (p.62), attack with six so enough are left to
--        recover (p.88).
-- Terms are our short paraphrase/labels of the book's names. Re-runnable.
BEGIN;
DELETE FROM game_source_principles WHERE source_id = 140;

WITH t(term, level, side, locator, links) AS (VALUES
 ('Penetration',                                   'fundamental', 'attack', 'p.34', 'penetration:same'),
 ('Dispersal (width and depth)',                   'fundamental', 'attack', 'p.34', 'width:same,x-attacking-depth:overlaps,x-spread-out:overlaps'),
 ('Movement',                                      'fundamental', 'attack', 'p.34', 'mobility:same'),
 ('Support',                                       'fundamental', 'attack', 'p.34', 'support:same'),
 ('Improvisation',                                 'fundamental', 'attack', 'p.34', 'improvisation:same'),
 ('1. Create an Advanced Area Action (AAA)',       'operational', 'attack', 'p.35', 'penetration:overlaps,progress:overlaps'),
 ('2a. Spread the opponent out horizontally',      'sub',         'attack', 'p.35', 'width:overlaps,x-spread-out:same'),
 ('2b. Spread the opponent out vertically',        'sub',         'attack', 'p.35', 'x-attacking-depth:overlaps,x-spread-out:overlaps'),
 ('2c. Draw the opposition into straight lines',   'sub',         'attack', 'p.35', 'break-organisation:overlaps'),
 ('3. Switch the ball (+2 lanes)',                 'sub',         'attack', 'p.35', 'x-switch-play:same'),
 ('4. Retain and play your way out',               'operational', 'attack', 'p.35', 'keep-ball:same'),
 ('Score, assist, assist the assist (the ladder)', 'operational', 'attack', 'p.15', 'finish:overlaps'),
 ('Preventing goals',                              'operational', 'defend', 'p.35', 'protect-goal:same'),
 ('Preventing assists',                            'operational', 'defend', 'p.35', 'protect-goal:overlaps,stop-progress:overlaps'),
 ('Preventing the key pass',                       'operational', 'defend', 'p.35', 'stop-progress:overlaps,interception:overlaps'),
 ('Winning the ball back (a byproduct)',           'operational', 'defend', 'p.35', 'win-back:overlaps'),
 ('Counter-press within about 5.5 seconds',        'sub',         'defend', 'p.62', 'immediate-regain:same'),
 ('Attack with six, enough left to recover',       'sub',         'both',   'p.88', 'x-rest-defence:same')
), ins AS (
  INSERT INTO game_source_principles (source_id, term, lang, level, side, locator, verified)
  SELECT 140, term, 'en', level, side, locator, true FROM t RETURNING id, term
)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT ins.id, p.id, split_part(l, ':', 2)
  FROM ins JOIN t ON t.term = ins.term
  CROSS JOIN LATERAL unnest(string_to_array(t.links, ',')) AS l
  JOIN game_play_principles p ON p.code = split_part(l, ':', 1)
 WHERE split_part(l, ':', 2) IN ('same', 'overlaps', 'part_of');
COMMIT;
