-- 5131: the mined pieces' "When" in words (their position written out, once): the trigger is the title's situation, no
-- separate situation line (the generator now writes it this way).
UPDATE game_model_pieces p SET trigger_text = split_part(p.title, ' → ', 1), situation = NULL
  FROM game_models m WHERE m.id = p.model_id AND m.era = '2015/16' AND p.pattern_id IS NULL;
