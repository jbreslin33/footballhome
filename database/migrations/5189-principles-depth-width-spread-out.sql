-- 5189: 📜 Depth and Width as separate attacking principles under "Spread out (dispersal)" (owner 11/30: "i would
-- dispersal width and depth for offense? or have them separate? like where is depth for offense?" · "yes separate
-- them but find all "principle" docs that insinuate depth in all its forms and that is the total sources for depth
-- right? same for widht?").  Every source term in the taxonomy that names depth / length / width in any language was
-- read and sorted by what it means:
--   same  = depth as length (stretch them long) or width (stretch them wide), alone or as a "width and depth" pair;
--   overlaps = depth used for something next to it: support behind the ball (USSF's classic "Depth"), or "play deep
--              before wide" = go forward / in behind first (KNVB, Denmark, Sweden, Moldova, Kazakhstan, Thailand).
-- The x-attacking-depth stub becomes Depth (code kept: migs 5184 link it by code); x-spread-out becomes the parent.
BEGIN;

UPDATE game_play_principles
   SET title = 'Spread out (dispersal)', level = 'fundamental', parent_id = NULL,
       aka = 'dispersal; use the whole pitch; width and depth',
       definition = 'Use the whole pitch, wide and long, so their lines have to spread and gaps open across them and between them.',
       is_not = 'Not everyone far apart: spread to open gaps, with Support still near the ball.'
 WHERE code = 'x-spread-out';

UPDATE game_play_principles
   SET title = 'Depth', level = 'fundamental',
       parent_id = (SELECT id FROM game_play_principles WHERE code = 'x-spread-out'),
       aka = 'length; stretch them long; profundidad; profondeur; Tiefe; 深さ',
       definition = 'Stretch them long: someone pins their last line and threatens to run in behind, someone sits between their lines, so their back line is pushed away from their midfield and space opens between the lines.',
       is_not = 'Not Support: depth here is the length of our shape, not the safe option behind the ball.'
 WHERE code = 'x-attacking-depth';

UPDATE game_play_principles
   SET parent_id = (SELECT id FROM game_play_principles WHERE code = 'x-spread-out')
 WHERE code = 'width';

UPDATE game_play_principles SET aka = 'support behind the ball; cobertura ofensiva' WHERE code = 'support';

INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT p.id, m FROM game_play_principles p, unnest(ARRAY['in_possession', 'to_attack']) m
 WHERE p.code IN ('x-attacking-depth', 'x-spread-out')
ON CONFLICT DO NOTHING;

-- Re-link: (source code, exact term, principle code, relation).  Upsert so a re-run lands the same.
WITH v(src, term, pcode, rel) AS (VALUES
 -- Depth = length
 ('fed-norway',            'strekk i lengderetning',                                  'x-attacking-depth', 'same'),
 ('book-the-football-philosophy-in-shadows-of-marcelo-bielsa', '2b. Spread the opponent out vertically', 'x-attacking-depth', 'same'),
 ('fed-indonesia',         'depth (meregang secara vertikal)',                        'x-attacking-depth', 'same'),
 -- width and depth named together: same on both
 ('book-the-football-philosophy-in-shadows-of-marcelo-bielsa', 'Dispersal (width and depth)', 'x-attacking-depth', 'same'),
 ('book-the-football-philosophy-in-shadows-of-marcelo-bielsa', 'Dispersal (width and depth)', 'width', 'same'),
 ('jfa',                   '幅&深さ (Width & Depth)',                                  'x-attacking-depth', 'same'),
 ('jfa',                   '幅&深さ (Width & Depth)',                                  'width', 'same'),
 ('fed-tahiti-ftf-u15-2023', 'Occupation largeur / profondeur',                       'x-attacking-depth', 'same'),
 ('fed-tahiti-ftf-u15-2023', 'Occupation largeur / profondeur',                       'width', 'same'),
 ('fed-switzerland',       'Spiel in Breite und Tiefe',                               'x-attacking-depth', 'same'),
 ('fed-switzerland',       'Spiel in Breite und Tiefe',                               'width', 'same'),
 ('costa-2009',            'Width and length',                                        'x-attacking-depth', 'same'),
 ('costa-2009',            'Width and length',                                        'width', 'same'),
 ('fed-poland',            'szerokość i głębia ataku',                                'x-attacking-depth', 'same'),
 ('fed-poland',            'szerokość i głębia ataku',                                'width', 'same'),
 ('fed-kazakhstan',        'Ширина и глубина',                                        'x-attacking-depth', 'same'),
 ('fed-kazakhstan',        'Ширина и глубина',                                        'width', 'same'),
 ('ussf-d-licence',        'Create attacking shape (height / width / depth) to encourage forward play', 'x-attacking-depth', 'overlaps'),
 -- depth = support behind the ball (stays same on Support)
 ('ussf-curriculum',       'Depth',                                                   'x-attacking-depth', 'overlaps'),
 ('ussf-d-licence',        'Depth (attack)',                                          'x-attacking-depth', 'overlaps'),
 -- depth = go forward / in behind first (stays on Penetration / Progress)
 ('knvb',                  'Depth before width',                                      'x-attacking-depth', 'overlaps'),
 ('fed-denmark',           'Spil dybt før bredt',                                     'x-attacking-depth', 'overlaps'),
 ('fed-sweden',            'Djupledsspel',                                            'x-attacking-depth', 'overlaps'),
 ('fed-sweden',            'vinna spelytor i djupled och att göra mål',               'x-attacking-depth', 'overlaps'),
 ('fed-moldova',           'Первичным принципом является глубина',                    'x-attacking-depth', 'overlaps'),
 ('fed-moldova',           'Не получается глубина, пробуем ширина',                   'x-attacking-depth', 'overlaps'),
 ('fed-kazakhstan',        'Первичным принципом является глубина атаки',              'x-attacking-depth', 'overlaps'),
 ('fed-thailand',          'Thai Style of Playing - associative style... switch the play to provoke imbalances... movements in depth that penetrate the defensive line', 'x-attacking-depth', 'overlaps'),
 ('costa-2009',            'Depth mobility',                                          'x-attacking-depth', 'overlaps'),
 -- Width
 ('book-the-football-philosophy-in-shadows-of-marcelo-bielsa', '2a. Spread the opponent out horizontally', 'width', 'same'),
 ('fed-indonesia',         'spread out (menyebar)',                                   'x-spread-out', 'same')
)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, v.rel
  FROM v JOIN game_sources s ON s.code = v.src
  JOIN game_source_principles t ON t.source_id = s.id AND t.term = v.term
  JOIN game_play_principles p ON p.code = v.pcode
ON CONFLICT (term_id, principle_id) DO UPDATE SET relation = EXCLUDED.relation;

-- Indonesia's vertical stretch is length, not support; Bielsa's two halves now sit on Width / Depth, not the parent.
DELETE FROM game_common_principle_links l USING game_source_principles t, game_sources s, game_play_principles p
 WHERE l.term_id = t.id AND t.source_id = s.id AND l.principle_id = p.id
   AND ((s.code = 'fed-indonesia' AND t.term = 'depth (meregang secara vertikal)' AND p.code = 'support')
     OR (s.code = 'book-the-football-philosophy-in-shadows-of-marcelo-bielsa'
         AND t.term IN ('2a. Spread the opponent out horizontally', '2b. Spread the opponent out vertically', 'Dispersal (width and depth)')
         AND p.code = 'x-spread-out'));
COMMIT;
