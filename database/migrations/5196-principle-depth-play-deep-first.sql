-- 5196: 📜 Depth: the "play deep before wide" sources count as Depth (owner 11/30: "so if 16 use depth then it should
-- have 16 sources? or are they not calling it a principle?" · "yes").  "Play deep first" needs someone deep to play
-- to — a man pinning their last line or running in behind — so it is depth as the direction of play, not only
-- Penetration.  KNVB, Denmark, Sweden, Moldova, Thailand overlaps → same (they stay on Penetration too).  USSF's
-- "Depth" = support behind the ball stays overlaps (counted on Support).
BEGIN;
WITH v(src, term) AS (VALUES
 ('knvb',         'Depth before width'),
 ('fed-denmark',  'Spil dybt før bredt'),
 ('fed-sweden',   'Djupledsspel'),
 ('fed-sweden',   'vinna spelytor i djupled och att göra mål'),
 ('fed-moldova',  'Первичным принципом является глубина'),
 ('fed-moldova',  'Не получается глубина, пробуем ширина'),
 ('fed-thailand', 'Thai Style of Playing - associative style... switch the play to provoke imbalances... movements in depth that penetrate the defensive line'))
UPDATE game_common_principle_links l SET relation = 'same'
  FROM v, game_sources s, game_source_principles t, game_play_principles p
 WHERE s.code = v.src AND t.source_id = s.id AND t.term = v.term
   AND l.term_id = t.id AND l.principle_id = p.id AND p.code = 'x-attacking-depth';
COMMIT;
