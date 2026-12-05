-- 5382: ⚖️ Law 10 — Determining the Outcome of a Match (logical order: Laws 1-4, 7, 8 done; 10 next on the 🗺 Map).
-- 10.1 a goal only when the WHOLE ball has passed over the goal line between the posts and under the crossbar. Before,
-- the engine had the whole ball over the line but tested the posts and bar at the ball's centre / underside: a ball half
-- across a post's line, or with its top above the bar, counted. Now World::wholeBallInGoal (the keeper's "going in"
-- reads it too), and the frame is there to stop the ball: World::hitWoodwork bounces it off round posts and a bar of
-- Law 1's 12 cm (the row was listed, not in the engine) standing on the goal line. Measured against StatsBomb PL 15/16:
-- 170 shots off the woodwork in 382 matches (outcome "Post"), 0.22 a team-match, 1.7 % of shots.
-- 10.2 the side with more goals wins, else a draw: the score already says it; extra time, away goals and penalties
-- are for competitions that need a winner (our league matches don't) — listed. 10.3 the shoot-out: listed, not built.
-- The keeper's throw straight into their goal (a goal kick) waits for keepers who throw (ours kick).
-- Checked 12/05 against https://www.theifab.com/laws/latest/determining-the-outcome-of-a-match/.
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (10, 10, 'law-10-outcome-of-a-match', 'Determining the Outcome of a Match',
        'A goal is scored when the whole of the ball passes over the goal line between the goalposts and under the crossbar, provided the scoring team committed no offence; a goalkeeper''s throw directly into the opponents'' goal is a goal kick; a goal signalled before the whole ball crossed is a dropped ball. The team scoring more goals wins, else the match is drawn. Where a winner is needed, only away goals, two periods of extra time of at most 15 minutes, and penalties (the shoot-out: a goal chosen by coin toss, five kicks each alternating, then sudden death; only players on the field at the end; numbers equalised) may be used.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (10, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 10 Determining the Outcome of a Match (10.1-10.3), https://www.theifab.com/laws/latest/determining-the-outcome-of-a-match/ — read 12/05', true);

UPDATE game_law_measures
   SET in_engine = true,
       what = 'Same width and depth, not more than 12 cm, white; the goal line as wide. Ours 12 cm, round, on the goal line (core::Pitch::postWidth): the ball comes off them (World::hitWoodwork).'
 WHERE law_id = 1 AND code = 'post_width_max_m';

INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'ball', 'woodwork_restitution', 0.79, '',
  'A ball off a post or the crossbar keeps this share of its speed into the frame (along it, all). Tadrist & Darbois Texier 2017, "Open questions on the impact of an inflated ball", arXiv 1708.01282, Table 2: football on a rigid surface e = 0.79 (measured 0-10 m/s; faster impacts keep less, so a shot''s rebound is likely a little lively). Mig 5382.');

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (54, 10, 'goal-whole-ball', 'Goal: the whole ball', 'The whole ball over the goal line, between the posts and under the bar → goal (World::wholeBallInGoal). Part of it still on or above the line, or across a post''s line → no goal.', 'referee', 'wired', 1),
 (55, 10, 'woodwork', 'Off the post or bar', 'The ball meets a post or the crossbar → it comes back off the frame, still in play unless it then crosses a line (World::hitWoodwork, Law 1''s 12 cm frame on the goal line).', 'referee', 'wired', 2),
 (56, 10, 'goal-no-offence', 'No offence by the scorers', 'The scoring team committed an offence before the ball went in → no goal; the offence''s restart. Ours: every offence the engine calls stops play when it happens, so no goal follows one (advantage not modelled).', 'referee', 'wired', 3),
 (57, 10, 'keeper-throw-in-goal', 'Keeper''s throw straight in', 'The goalkeeper throws the ball directly into the opponents'' goal → goal kick. Our keepers kick their distribution: not reached.', 'referee', 'teaching', 4),
 (58, 10, 'goal-signalled-early', 'Goal signalled too soon', 'The referee signals a goal before the whole ball crossed the line → dropped ball. Ours never signals early.', 'referee', 'teaching', 5),
 (59, 10, 'winning-team', 'Who wins', 'More goals → that side wins; level → a draw (the score at full time).', 'referee', 'wired', 6),
 (60, 10, 'winner-needed', 'When a winner is needed', 'The competition needs a winner after a draw → away goals, extra time (two periods of at most 15 minutes) or penalties, alone or together; nothing else. Our league matches may be drawn: not modelled.', 'referee', 'teaching', 7),
 (61, 10, 'penalty-shoot-out', 'The penalty shoot-out', 'After the match: coin toss for the goal, coin toss for who kicks first; five each alternating, sudden death after; every eligible player once before anyone twice; numbers equalised; the others in the centre circle. Not modelled.', 'referee', 'teaching', 8);

INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, suggested, confidence, in_sim) VALUES
 ('law_goal_whole_ball', 'game/src/core/World.cpp', 1474, 'World::crossedLine', 'World', 'Law 10.1 (mig 5382)', 'team',
  'A goal only when the whole ball has crossed the goal line between the posts and under the crossbar.', 'unnamed', 'law-10-goal', 'high', true),
 ('law_woodwork', 'game/src/core/World.cpp', 1420, 'World::hitWoodwork', 'World', 'Law 1/10 (mig 5382)', 'team',
  'The ball comes off the goalposts and crossbar (Law 1''s 12 cm round frame on the goal line) at the measured restitution of a football on a rigid surface.', 'unnamed', 'law-10-goal', 'high', true);

UPDATE game_taxonomy_categories
   SET gap = replace(gap, 'Law 10 not listed; ', 'extra time and the shoot-out not modelled; ')
 WHERE code = 'laws';
COMMIT;
