-- 5380: ⚖️ Law 8 — The Start and Restart of Play (logical order: Laws 1-4 and 7 done, 8 next on the 🗺 Map).
-- Wired: the kick-off (8.1) — every man walks back into his own half, the side not kicking off outside 9.15 m
-- (Brain::keepLawDistance), and the World takes no kick-off before the referee's signal, i.e. until they are
-- (World::kickoffSet). Before, nothing held either: men stood where the goal or the half left them.
-- The dropped ball (8.2), at the ball's spot when play stopped: in a penalty area for that keeper; outside for the
-- carrier, or with the ball free for the nearest of the side that last touched it; only he may touch it, everyone
-- else of both sides 4 m off (before: for the last toucher's side, anyone of it, opponents only kept off).
-- The two distances are Law rows now (law.8.*): the kick-off's 9.15 m leaves tactic_restarts (its law_m only fed the
-- engine), the drop's 4 m was a code default (physics.restart.drop_law_m, never a row).
-- NOT YET: teams changing ends at half-time (team 0 attacks +x in ~119 places — its own slice), the coin toss, the
-- kicker's second touch, retakes. Checked 12/05 against https://www.theifab.com/laws/latest/the-start-and-restart-of-play/.
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (8, 8, 'law-8-start-and-restart', 'The Start and Restart of Play',
        'The kick-off starts each half (and each half of extra time) and restarts after a goal: the coin toss, ends changed at half-time, every player in his own half, opponents 9.15 m away, the ball still on the centre mark, the referee''s signal, in play when kicked and clearly moving. The dropped ball restarts play the referee stopped when no other restart applies: for the defending keeper if the ball was in his penalty area, else for one player of the side that had or would have won it, at its spot; everyone else 4 m away; in play when it touches the ground.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (8, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 8 The Start and Restart of Play (8.1-8.2), https://www.theifab.com/laws/latest/the-start-and-restart-of-play/ — read 12/05', true);

INSERT INTO game_law_measures (law_id, code, title, what, value, unit, law_min, law_max, in_engine, sort_order) VALUES
 (8, 'kickoff_distance_m', 'Kick-off distance', 'Opponents of the side kicking off at least 9.15 m (10 yds) from the ball until it is in play; every player but the taker in his own half.', 9.15, 'm', 9.15, NULL, true, 1),
 (8, 'dropped_ball_distance_m', 'Dropped-ball distance', 'All other players, of both teams, at least 4 m (4.5 yds) from the ball until it is in play.', 4, 'm', 4, NULL, true, 2);

UPDATE tactic_restarts SET law_m = NULL WHERE code = 'kick_off';   -- Law 8's row owns the 9.15 m (the plans keep the zone)

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (45, 8, 'kickoff-positions', 'Kick-off: own half, 9.15 m', 'Kick-off → every player but the taker in his own half (on the halfway line counts), the side not kicking off 9.15 m from the ball → else no signal; the men walk back.', 'referee', 'wired', 1),
 (46, 8, 'kickoff-signal', 'Kick-off on the referee''s signal', 'Ball still on the centre mark, everyone set → the signal; kicked and clearly moving → in play.', 'referee', 'wired', 2),
 (47, 8, 'kickoff-after-goal', 'Kick-off after a goal', 'A goal → the side that conceded kicks off.', 'referee', 'wired', 3),
 (48, 8, 'change-ends', 'Second half: ends changed', 'Half-time → the teams change ends and attack the other goals; the side that did not kick off the first half kicks off the second. The engine changes the kick-off, not the ends (team 0 attacks +x all match).', 'referee', 'teaching', 4),
 (49, 8, 'coin-toss', 'The coin toss', 'Before the match → the winner picks the end to attack in the first half or the kick-off; the other side gets the other. The engine: home kicks off, matches alternate.', 'referee', 'teaching', 5),
 (50, 8, 'kickoff-second-touch', 'Kicker touches it again', 'The kick-off taker touches the ball again before another player → indirect free kick (direct for handball); any other kick-off offence → retaken.', 'referee', 'teaching', 6),
 (51, 8, 'kickoff-own-goal', 'Kick-off straight into his own goal', 'A goal may be scored straight from the kick-off against the opponents; straight into the kicker''s own goal → corner kick to the opponents.', 'referee', 'teaching', 7),
 (52, 8, 'dropped-ball-who', 'Dropped ball: for whom, where', 'Play stopped, no other restart → dropped where the ball was: in the penalty area for the defending keeper; outside for one player of the side that had or would have won it (else the last toucher''s side). Everyone else 4 m off.', 'referee', 'wired', 8),
 (53, 8, 'dropped-ball-retake', 'Dropped ball dropped again', 'Touches a player before the ground, or leaves the field after the ground untouched → dropped again; into a goal without two players touching it → goal kick (their goal) or corner (his own).', 'referee', 'teaching', 9);

INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, suggested, confidence, in_sim) VALUES
 ('law_kickoff_signal', 'game/src/core/World.cpp', 2257, 'World::kickoffSet', 'World', 'Law 8.1 (mig 5380)', 'team',
  'No kick-off before the referee''s signal: every man but the taker in his own half, the side not kicking off 9.15 m from the ball.', 'unnamed', 'law-8-kickoff', 'high', true),
 ('law_kickoff_own_half', 'game/src/ai/Brain.cpp', 955, 'Brain::keepLawDistance', 'Brain', 'Law 8.1 (mig 5380)', 'team',
  'At a kick-off each man walks back into his own half (a stride clear of the line); the side not kicking off also a stride outside 9.15 m of the ball.', 'unnamed', 'law-8-kickoff', 'high', true),
 ('law_dropped_ball_keeper', 'game/src/core/World.cpp', 1793, 'World::tickStoppage', 'World', 'Law 8.2 (mig 5380)', 'keeper',
  'Play stopped with the ball in a penalty area: the dropped ball is for that side''s keeper, there.', 'unnamed', 'law-8-dropped-ball', 'high', true),
 ('law_dropped_ball_receiver', 'game/src/ai/Brain.cpp', 946, 'Brain::keepLawDistance', 'Brain', 'Law 8.2 (mig 5380)', 'individual',
  'The man a dropped ball is for walks to it and takes it; only he may touch it, everyone else of both sides stays 4 m off.', 'unnamed', 'law-8-dropped-ball', 'high', true);

UPDATE game_engine_behaviours
   SET what = 'At their dead ball each of ours stops at, or backs off to, the Law''s distance: 2 m from a throw, 9.15 m from a corner or free kick; at a dropped ball all but the one it is for, of both sides, 4 m (Law 8.2, mig 5380).'
 WHERE code = 'law_distance_at_restart';

UPDATE game_taxonomy_categories
   SET holds = 'game_ref_laws (the referee''s Laws) · game_law_measures (every number a Law sets; core::Pitch reads Law 1, core::MatchBall Law 2, core::TeamSize Law 3, core::MatchDuration Law 7, the Brain and World Law 8''s distances) · physics settings',
       gap = 'Law 10 not listed; teams never change ends; zones and physics not rows; lines zero-width; ball pressure, substitutes, cards, medical breaks not modelled; 12 of the 2015/16 keeper kits not found (Villa none); restart distances (Laws 13-17) still in tactic_restarts'
 WHERE code = 'laws';
COMMIT;
