-- 5199: 📜 Partial libero (cover two) — a defending sub-principle (owner 11/30: "check partial libero concept via
-- bielsa" · "if there is man more dangerous you can't just let him pass you have to partially liberate yourself to
-- cover both").  The one-player version of Delay: outnumbered, don't stay glued to your man or press a 1v2 — stand
-- between your man and the more dangerous one and cover both until help arrives.  "Partial libero" as a name was not
-- found in our books or on the web (11/30); the behaviour is: Box Midfield p.26 and Pivots p.31 (outnumbered, one
-- player sits between two opponents), Bielsa Thirteen Steps p.24 (your man too far: stand between ball and him or a
-- free attacker, cut the lane), Simeone p.254 (CM can't get back → CB stays central and delays).  No parent card, so
-- nothing lists twice.  Re-runnable.
BEGIN;
INSERT INTO game_play_principles (code, side, title, aka, definition, is_not, sort_order, level)
SELECT 'partial-libero', 'defend', 'Partial libero (cover two)',
       'cover two; sit between two; half free; balance player; Bielsa''s partial libero',
       'When a second attacker is more dangerous than your man, don''t stay glued to your man and let him through: partly free yourself, stand between the two, close enough to get back to your man while blocking the more dangerous one, until help arrives or we are one up.',
       'Not leaving your man free: you still cover him, and go back to him the moment the danger passes.',
       92, 'sub'
 WHERE NOT EXISTS (SELECT 1 FROM game_play_principles WHERE code = 'partial-libero');

INSERT INTO game_play_principle_moments (principle_id, moment)
SELECT p.id, m FROM game_play_principles p, unnest(ARRAY['out_of_possession', 'to_defend']) m
 WHERE p.code = 'partial-libero' ON CONFLICT DO NOTHING;

DELETE FROM game_source_principles WHERE (source_id, term) IN (
 (459, 'Outnumbered: one player sits between two opponents instead of marking one'),
 (460, 'Outnumbered: the balanced man sits between two and covers both'),
 (128, 'CM can''t get back: the centre back stays central and delays instead of jumping'));

WITH t(source_id, term, locator, rel) AS (VALUES
 (459, 'Outnumbered: one player sits between two opponents instead of marking one', 'p.26',  'same'),
 (460, 'Outnumbered: the balanced man sits between two and covers both',            'p.31',  'same'),
 (128, 'CM can''t get back: the centre back stays central and delays instead of jumping', 'p.254', 'overlaps')
), ins AS (
  INSERT INTO game_source_principles (source_id, term, lang, level, side, locator, verified)
  SELECT source_id, term, 'en', 'sub', 'defend', locator, true FROM t RETURNING id, source_id, term
)
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT ins.id, p.id, t.rel FROM ins JOIN t ON t.source_id = ins.source_id AND t.term = ins.term
  JOIN game_play_principles p ON p.code = 'partial-libero';

-- Bielsa p.24 (already a Delay term) is this behaviour too.
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT t.id, p.id, 'same' FROM game_source_principles t, game_play_principles p
 WHERE t.source_id = 483 AND t.term = 'On a loss: find your man, else cut the lane and delay progression' AND p.code = 'partial-libero'
ON CONFLICT DO NOTHING;
COMMIT;
