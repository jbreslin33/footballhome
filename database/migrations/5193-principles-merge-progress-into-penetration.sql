-- 5193: 📜 Progress merged into Penetration; Stop their progress kept (owner 11/30: "is progress another way to say
-- penetration?" · "i gotta push back. as a principle it sure sounds like penetration (breaking a line) is same as
-- progress." · "merge progress into penetration, keep stop their progress").  Progress's terms move to Penetration:
-- the play-forward / advance wording as same, the build-up phase wording ("building up", "play out from the back")
-- and anything that was only overlapping as overlaps.  Its game-model mentions move too.  Attacking aims now read
-- Keep the ball → Penetration → Finish; defending keeps Win it back → Stop their progress → Deny the shot.
BEGIN;
INSERT INTO game_common_principle_links (term_id, principle_id, relation)
SELECT l.term_id, pen.id,
       CASE WHEN l.relation <> 'same'
              OR t.term ~* '(build|opbygning|uppbyggnad|construyendo|play out|produire du jeu)' THEN 'overlaps'
            ELSE 'same' END
  FROM game_common_principle_links l
  JOIN game_play_principles pro ON pro.id = l.principle_id AND pro.code = 'progress'
  JOIN game_source_principles t ON t.id = l.term_id
  CROSS JOIN game_play_principles pen WHERE pen.code = 'penetration'
ON CONFLICT (term_id, principle_id) DO UPDATE
  SET relation = CASE WHEN game_common_principle_links.relation = 'same' OR EXCLUDED.relation = 'same' THEN 'same'
                      ELSE EXCLUDED.relation END;

INSERT INTO game_model_principles (model_id, principle_id, moment, emphasis, own_words)
SELECT mp.model_id, pen.id, mp.moment, mp.emphasis, mp.own_words
  FROM game_model_principles mp JOIN game_play_principles pro ON pro.id = mp.principle_id AND pro.code = 'progress'
  CROSS JOIN game_play_principles pen WHERE pen.code = 'penetration'
ON CONFLICT DO NOTHING;

DELETE FROM game_model_principles WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'progress');
DELETE FROM game_common_principle_links WHERE principle_id = (SELECT id FROM game_play_principles WHERE code = 'progress');
DELETE FROM game_play_principles WHERE code = 'progress';

UPDATE game_play_principles SET aka = 'going forward; progress; play forward; break the line; progresar; progresser'
 WHERE code = 'penetration';
COMMIT;
