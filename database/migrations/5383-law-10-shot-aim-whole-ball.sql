-- 5383: ⚖️ Law 10.1 follow-up — a shot aimed from the crossing table's on-target cells lands where the WHOLE ball goes in.
-- The table (StatsBomb PL 15/16, game/scripts/benchmarks_statsbomb_placement.py) builds its on-target cells from goals
-- and saves — balls wholly between the posts and under the bar — and its miss cells from misses at the line, the shots
-- off the woodwork ("Post") among them. Drawn up to the cells' edges (the frame's lines), a "goal" or "save" aim could
-- sit half across a post or the bar; with the frame in the engine (mig 5382) those hit it: 0.56 shots off the
-- woodwork a team-match v the real 0.22. Now an on-target draw stays a ball radius inside the post and a ball's height
-- under the bar (aim_z is the ball's underside); the miss cells keep their spread, and with it the real post hits.
BEGIN;
INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, suggested, confidence, in_sim) VALUES
 ('poss_shot_aim_whole_ball', 'game/src/ai/Possession.cpp', 295, 'Possession (shot)', 'Possession', 'Law 10.1 (mig 5383)', 'individual',
  'A shot aimed from the real crossing table''s on-target cells (goals and saves) lands where the whole ball goes in: a radius inside the post, a ball''s height under the bar.', 'unnamed', 'law-10-goal', 'high', true);
COMMIT;
