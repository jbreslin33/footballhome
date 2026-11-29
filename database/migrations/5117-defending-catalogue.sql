-- 5117: 🛡 Defending — everything a player can be doing when they have the ball (#football-taxonomy tab).
-- Owner 11/29: "we need to lay out all basic things a player can be doing … then see how we can categorize them …
-- and even see what to do with the exotic ones". The categories are the principles of defence he named —
-- "pressure, cover, balance, recovery": Pressure = on the ball; Cover = off either shoulder of the pressure, goal-side
-- ("cover is either side of pressure"); Balance = not in the ball area, guarding the escapes ("in case of switch or
-- through ball or back pass"); Recovery = the ball is past him (and may press from behind — "a 9 double teaming the
-- 6 with the 10"). Plus Keeper, Every moment (habits under every state), Team calls (the team decides, every man
-- follows) and Their restart (ball dead).
-- category → job → action is the statechart to come (Role state → machine under it → its states).
-- COMPLETE: every defending concept (out_of_possession / to_defend, and the defending set pieces) hangs under at least
-- one action — the migration refuses otherwise. A concept may sit under more than one action.
BEGIN;

CREATE TABLE IF NOT EXISTS game_def_categories (
  id serial PRIMARY KEY,
  code text NOT NULL UNIQUE,
  coach_word text NOT NULL,          -- what the coach shouts: PRESSURE
  question text NOT NULL,            -- what the player asks himself
  meaning text NOT NULL,             -- what it is / is not
  is_role boolean NOT NULL DEFAULT false,   -- one of the Role machine's defending states
  sort_order int NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS game_def_jobs (
  id serial PRIMARY KEY,
  category_id int NOT NULL REFERENCES game_def_categories(id) ON DELETE CASCADE,
  code text NOT NULL UNIQUE,
  title text NOT NULL,
  question text NOT NULL,
  sort_order int NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS game_def_actions (
  id serial PRIMARY KEY,
  job_id int NOT NULL REFERENCES game_def_jobs(id) ON DELETE CASCADE,
  code text NOT NULL UNIQUE,
  title text NOT NULL,
  voice text NOT NULL,               -- the player's own words while doing it
  is_basic boolean NOT NULL DEFAULT true,   -- false = exotic: system-specific, rare, or a misfit to decide on
  note text,
  sort_order int NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS game_def_action_concepts (
  action_id int NOT NULL REFERENCES game_def_actions(id) ON DELETE CASCADE,
  concept_id int NOT NULL REFERENCES game_concepts(id) ON DELETE CASCADE,
  PRIMARY KEY (action_id, concept_id)
);

INSERT INTO game_def_categories (code, coach_word, question, meaning, is_role, sort_order) VALUES
 ('pressure', 'PRESSURE', 'Am I the nearest? Then I go.',
  'On the ball, or on the man about to receive it. Can be two men at once (the trap: one in front, one from behind).', true, 10),
 ('cover', 'COVER', 'My mate''s gone — I get off his shoulder, goal-side, in case he''s beaten.',
  'At an angle off either shoulder of the pressure, goal-side. At most one each side; the touchline can be the other.', true, 20),
 ('balance', 'BALANCE', 'I''m not in the ball area — which escape am I guarding?',
  'Everyone goal-side who is not pressure or cover. Does not add to the ball: guards the switch, the ball in behind, the back pass, the runner, the box. Tuck in, but see your man.', true, 30),
 ('recovery', 'RECOVERY', 'The ball is past me — how do I get back into it?',
  'The ball is between him and our goal. Gets back first: to his spot, with his man, or through the ball (press from behind).', true, 40),
 ('keeper', 'KEEPER', 'Where must I be to save it, or to stop it before it is a shot?',
  'The keeper''s own state, outside the four.', true, 50),
 ('always', 'EVERY MOMENT', 'Can I see the ball and my man? Have I told my mates?',
  'Habits under every state: scanning, body shape, talking. Not a state of their own.', false, 60),
 ('team', 'TEAM CALLS', 'What has the team decided?',
  'Where we defend, when we press, how we mark, what we do when we lose it — the team''s choice, every man follows. Shown once, not inside every brain.', false, 70),
 ('restart', 'THEIR RESTART', 'Ball''s dead — where is my set-piece spot?',
  'Throw-ins, corners, free kicks against us. Once the ball is live everyone falls back into the four.', false, 80)
ON CONFLICT (code) DO NOTHING;

INSERT INTO game_def_jobs (category_id, code, title, question, sort_order)
SELECT c.id, j.code, j.title, j.question, j.sort_order
  FROM (VALUES
   ('pressure', 'p_get',     'Get to the ball',          'How do I get there?', 10),
   ('pressure', 'p_contain', 'Stop him going forward',   'Can I slow him till help comes?', 20),
   ('pressure', 'p_win',     'Win the ball',             'Is it time to win it?', 30),
   ('pressure', 'p_trap',    'Trap him with a mate',     'Is a mate coming? Two of us on him.', 40),
   ('pressure', 'p_lost',    'Just lost it: win it back','We just lost it and I''m nearest — go now.', 50),
   ('cover',    'c_cover',   'Cover the presser',        'Which shoulder, how far?', 10),
   ('cover',    'c_fill',    'Fill the gap he left',     'A mate jumped out — whose space do I take?', 20),
   ('balance',  'b_block',   'Hold the block',           'Am I tucked in and in shape?', 10),
   ('balance',  'b_line',    'The back line',            'Step, hold or drop?', 20),
   ('balance',  'b_mark',    'Mark a man',               'Where''s my man, and where do I stand on him?', 30),
   ('balance',  'b_screen',  'Screen a pass (cover shadow on purpose)', 'Which pass do I keep in my shadow?', 40),
   ('balance',  'b_box',     'Defend the box',           'Ball near our box — what''s my box job?', 50),
   ('recovery', 'r_back',    'Get back',                 'Which way back: my spot, my man, or through the ball?', 10),
   ('recovery', 'r_loss',    'Just lost it: get between it and our goal', 'We lost it ahead of me — what do I protect first?', 20),
   ('keeper',   'k_keep',    'Keep goal',                'Set, sweep, or come for it?', 10),
   ('always',   'a_see',     'See',                      'Ball and man — have I checked my shoulder?', 10),
   ('always',   'a_talk',    'Talk',                     'Have I told my mates?', 20),
   ('team',     't_where',   'Where and how high we defend', 'Where do we engage, and what do we protect?', 10),
   ('team',     't_when',    'When we press',            'What is our trigger?', 20),
   ('team',     't_how',     'How we mark',              'Zonal, man, or a free man?', 30),
   ('restart',  's_throw',   'Their throw-in',           'Who is mine near the ball?', 10),
   ('restart',  's_corner',  'Their corner',             'My zone or my man?', 20),
   ('restart',  's_freekick','Their free kick',          'Wall or runner?', 30)
  ) AS j(cat, code, title, question, sort_order)
  JOIN game_def_categories c ON c.code = j.cat
ON CONFLICT (code) DO NOTHING;

CREATE TEMP TABLE _def (job text, sort int, code text, title text, voice text, basic boolean, concepts text[]) ON COMMIT DROP;
INSERT INTO _def VALUES
 -- PRESSURE
 ('p_get', 10, 'close_down',   'Close him down',                    'Sprint at him, slow down at the end.', true,  '{close-down,straight-fast,slow-down-approach}'),
 ('p_get', 20, 'press_angle',  'Press with a curve (shadow behind me)', 'Curve my run so the pass behind me stays in my shadow.', true, '{cover-shadow,shadow-second-man,winger-press-angle,nine-curve-press}'),
 ('p_get', 30, 'blind_side',   'Come from his blind side',          'He can''t see me coming.', true, '{blind-side-press}'),
 ('p_get', 40, 'arrive',       'Arrive right',                      'Stop short, side-on — or follow through, or step to the shot.', true, '{stop-short,follow-through,step-to-shot,side-on-jockey}'),
 ('p_get', 50, 'step_out',     'Step out of the line onto him',     'He''s between the lines — I leave the line and go.', true, '{step-out,wide-cb-steps,pivot-step,wingback-jump}'),
 ('p_contain', 10, 'jockey',   'Stay on my feet, show him one way', 'Don''t dive in. Show him outside, onto his weak foot.', true, '{restraint,jockey-angle,side-on-jockey,show-weaker-foot,engage-or-contain}'),
 ('p_contain', 20, 'delay',    'Delay him',                         'Slow him down so my mates get back.', true, '{delay,defend-outnumbered,outnumbered-show-cover}'),
 ('p_contain', 30, 'block_path','Block his path to goal',           'Stand in his line to goal — narrow the angle.', true, '{block-path-to-goal,narrow-angle}'),
 ('p_win', 10, 'tackle',       'Tackle',                            'Ball''s off his foot — now.', true, '{tackle-timing,win-duel,engage-or-contain,press-the-bad-touch}'),
 ('p_win', 20, 'shoulder',     'Shoulder to shoulder, run with him','Turn, run with him, win it on the shoulder.', true, '{shoulder-charge,drop-step}'),
 ('p_win', 30, 'block_shot',   'Block the shot or the cross',       'Get my body in front of it.', true, '{block-shot-line,deny-the-cross}'),
 ('p_win', 40, 'loose_ball',   'First to the loose ball',           'It''s loose — mine.', true, '{win-first-contact,react-to-rebound}'),
 ('p_win', 50, 'intercept',    'Read and intercept the pass',       'I see where it''s going — get there first.', true, '{intercept,loose-pass-trap}'),
 ('p_trap', 10, 'double_team', 'Double up: two of us on him',       'He''s on the line or facing his own goal — squeeze him with my mate.', true, '{double-team,touchline-trap,back-to-goal-trap}'),
 ('p_trap', 20, 'press_from_behind', 'Press him from behind',       'He''s facing our 10 and can''t see me — come through his back.', true, '{press-backward}'),
 ('p_trap', 30, 'keep_pressing','Keep pressing the next man',       'He passed it — I go to the next one.', true, '{press-through,double-press}'),
 ('p_lost', 10, 'counter_press','Win it straight back',             'We just lost it — nearest goes, no moaning.', true, '{counter-press,access-counter-press,lane-counter-press,counter-press-window,nearest-decides,zero-pause-switch}'),
 ('p_lost', 20, 'tactical_foul','Stop the counter with a foul',     'Can''t win it, can''t stop him — take the foul now.', false, '{tactical-foul}'),
 -- COVER
 ('c_cover', 10, 'cover_angle','Off his shoulder, goal-side',       'Behind him at an angle, close enough to step in.', true, '{cover}'),
 ('c_cover', 20, 'wide_pair',  'Wide pair: one presses, one covers','My winger''s gone — I cover him.', true, '{deny-the-switch}'),
 ('c_cover', 30, 'cb_slides',  'Slide out to cover the full-back',  'My full-back jumped — I slide out behind him.', true, '{cb-slides-wide,wingback-jump}'),
 ('c_cover', 40, 'permuta',    'Swap jobs after the cover steps in','I stepped in — he takes my place.', false, '{permuta}'),
 ('c_fill', 10, 'fill_gap',    'Fill the gap he left',              'He jumped — I take his space.', true, '{fill-fullback-space,pivot-fills-cb-gap,pivot-shift-halfspace,slide-for-absent-winger}'),
 -- BALANCE
 ('b_block', 10, 'tuck_in',    'Tuck in on the far side',           'Tuck in, but see my man.', true, '{balance,pack-the-middle}'),
 ('b_block', 20, 'compact',    'Stay compact, shift with the ball', 'Short distances — move as one.', true, '{compact-block,block-slide}'),
 ('b_block', 30, 'screen_four','Screen the back four',              'Sit in front of the line — nothing through the middle.', true, '{screen-back-four}'),
 ('b_block', 40, 'outlet',     'Stay up as the outlet',             'I don''t chase — I''m the out-ball when we win it.', false, NULL),
 ('b_line', 10, 'hold_line',   'Hold the line',                     'Stay level with my centre-back.', true, '{line-hold,cbs-hold-goal-width}'),
 ('b_line', 20, 'step_up',     'Step up',                           'Ball covered, or a back pass — up.', true, '{line-step,backpass-step-up,push-up}'),
 ('b_line', 30, 'drop',        'Drop',                              'Open ball — drop, protect the space behind.', true, '{line-drop-open-ball}'),
 ('b_line', 40, 'offside_step','Step for offside',                  'All together, now.', true, '{offside-trap}'),
 ('b_line', 50, 'deep_sweeper','Sweep behind the line',             'I sit behind the line and mop up.', false, '{deep-sweeper}'),
 ('b_mark', 10, 'know_man',    'Know my man',                       'Who''s mine?', true, '{direct-opponent,match-up,marking}'),
 ('b_mark', 20, 'mark_stand',  'Where I stand on him',              'Goal-side, ball side; tighter near the ball and near our goal.', true, '{mark-position,near-tight-far-zone,tighten-near-goal,pressing-distance,hold-between}'),
 ('b_mark', 25, 'straddle',    'Straddle two of them',              'Halfway between two — I can get to either.', false, '{straddle}'),
 ('b_mark', 30, 'ball_to_man', 'Ball goes to my man',               'Jump the pass, stop him turning, or contain.', true, '{defend-your-man,jump-the-pass,know-when-not-to-jump,free-man-jumps}'),
 ('b_mark', 40, 'track_runner','Track the runner',                  'He''s running — I go with him.', true, '{track-the-runner,follow-the-dropper}'),
 ('b_mark', 50, 'hand_over',   'Pass him on / take the bigger threat','He''s in your zone now — I take the dangerous one.', true, '{hand-over-man,marking-chain-shift,take-most-dangerous}'),
 ('b_screen', 10, 'cut_back_pass','Cut the back pass',              'Keep their 6 in my shadow — no reset.', true, '{cut-the-back-pass,screen-the-pivot,press-the-rebalance}'),
 ('b_screen', 20, 'cut_switch','Cut the switch',                    'Stand where the switch has to go through me.', true, '{cut-the-switch,shadow-the-line}'),
 ('b_screen', 30, 'keep_in_shadow','Keep a man in my shadow',       'I leave my mark but keep him behind me.', true, '{keep-man-in-shadow,free-shadow-danger,deter,cut-the-key-link,close-the-channel}'),
 ('b_box', 10, 'defend_cross', 'Win the box on crosses',            'Attack the ball in my area.', true, '{defend-the-cross,win-first-contact}'),
 ('b_box', 20, 'penalty_spot', 'Own the penalty spot',              'Nobody arrives there free.', true, '{penalty-spot-guard}'),
 ('b_box', 30, 'cutback_zone', 'Guard the cut-back zone',           'The ball back to the spot — I''m there.', true, '{guard-cutback-zone}'),
 ('b_box', 40, 'clear',        'Clear it',                          'Danger — get it out, high and wide.', true, '{clear-the-danger}'),
 ('b_box', 50, 'aerial_cover', 'Play off for the long ball',        'Mate goes up for it — I sit behind for the knock-down.', true, '{play-off-long-ball}'),
 -- RECOVERY
 ('r_back', 10, 'recover_goal_side','Sprint back goal-side',        'Get between the ball and our goal first.', true, '{recover,get-back}'),
 ('r_back', 20, 'recover_spot','Back to my spot',                   'Back into the block.', true, '{chain-recover,press-broken-reset}'),
 ('r_back', 30, 'recover_man', 'Back with my man',                  'Find my man on the way back.', true, '{find-your-man}'),
 ('r_back', 40, 'recover_through','Back through the ball',          'Ball''s in front of our 10 — I come back through it and squeeze.', true, '{press-backward}'),
 ('r_loss', 10, 'collapse',    'Collapse the centre',               'We lost it — protect the middle first.', true, '{collapse-centre-on-loss,screen-transition}'),
 ('r_loss', 20, 'expect_long', 'Expect the direct ball',            'They''ll go long — drop now.', true, '{drop-on-loss}'),
 -- KEEPER
 ('k_keep', 10, 'keeper_set',  'Set on the ball line',              'Feet set as he shoots.', true, '{keeper-set-position}'),
 ('k_keep', 20, 'keeper_sweep','Sweep behind the line',             'Ball over the top — I''m out.', true, '{sweep}'),
 ('k_keep', 30, 'keeper_1v1',  '1v1: stay big',                     'Big and patient — make him decide.', true, '{keeper-1v1}'),
 ('k_keep', 40, 'command_box', 'Command the box',                   'My ball — "keeper!"', true, '{command-box}'),
 -- EVERY MOMENT
 ('a_see', 10, 'scan',         'Check my shoulder',                 'Where''s my man, where''s the space?', true, '{scan-defending}'),
 ('a_see', 20, 'see_both',     'See ball and man',                  'Open body — both in view.', true, '{face-the-play}'),
 ('a_talk', 10, 'calls',       'Talk: squeeze, line, show him, adjust your shadow', 'Tell them.', true, '{call-squeeze,call-line,call-show-him,call-adjust-shadow}'),
 -- TEAM CALLS
 ('t_where', 10, 'block_height','How high we defend',               'Where we start pressing.', true, '{block-height,engage-line}'),
 ('t_where', 20, 'protect_middle','Protect the middle',             'Inside first — make them go wide.', true, '{close-the-centre,central-trap,lock-the-door}'),
 ('t_where', 30, 'lock_side',  'Lock the side',                     'Trap them on one side.', true, '{lock-the-side}'),
 ('t_where', 40, 'press_unit', 'Press as a unit',                   'All together or not at all.', true, '{press-as-unit,press-minus-one}'),
 ('t_where', 50, 'drop_five',  'Wing-back drops to make five',      'Our shape becomes a back five.', true, '{wingback-drop-five}'),
 ('t_where', 60, 'bait',       'Leave a door open (bait)',          'Let them play there — then spring it.', false, '{open-lane-bait}'),
 ('t_when', 10, 'triggers',    'Press triggers',                    'Square pass, back pass, pass to the full-back, bad touch — go.', true, '{lateral-pass-trigger,press-the-full-back,backpass-step-up,press-the-bad-touch}'),
 ('t_when', 20, 'nine_starts', 'The 9 starts the press',            'When our 9 goes, we go.', true, '{nine-starts-press,hurry-the-keeper}'),
 ('t_when', 30, 'far_jump',    'Far winger jumps the second centre-back','Ball switched across their back line — far winger jumps.', false, '{far-winger-jump,hunting-nine}'),
 ('t_how', 10, 'zonal',        'Zonal marking',                     'Defend my zone, mark who enters it.', true, '{zonal-marking}'),
 ('t_how', 20, 'man_mark',     'Man-to-man marking',                'I go where my man goes.', true, '{man-mark}'),
 ('t_how', 30, 'libero',       'A free man at the back',            'One spare behind the markers.', false, '{libero}'),
 -- THEIR RESTART
 ('s_throw', 10, 'their_throw','Defend their throw-in',             'Mark near the ball, squeeze the space.', true, '{defend-throw-in,press-their-throw}'),
 ('s_corner', 10, 'corner_zonal','Corner: own my zone',             'Attack the ball in my zone.', true, '{corner-zonal}'),
 ('s_corner', 20, 'corner_man', 'Corner: my man',                   'Goal-side and touch-tight through the second ball.', true, '{corner-man}'),
 ('s_corner', 30, 'corner_edge','Corner: guard the edge of the box','Win the clearance, block the second shot.', true, '{corner-edge-guard}'),
 ('s_freekick', 10, 'wall',    'Set the wall / guard the runner',   'Keeper calls the number; I guard the end of the wall.', true, '{set-the-wall}');

INSERT INTO game_def_actions (job_id, code, title, voice, is_basic, sort_order)
SELECT j.id, d.code, d.title, d.voice, d.basic, d.sort FROM _def d JOIN game_def_jobs j ON j.code = d.job
ON CONFLICT (code) DO NOTHING;

-- every named concept must exist
DO $$
DECLARE missing text;
BEGIN
  SELECT string_agg(n, ', ') INTO missing FROM (SELECT DISTINCT unnest(concepts) n FROM _def) x
   WHERE NOT EXISTS (SELECT 1 FROM game_concepts c WHERE c.name = x.n);
  IF missing IS NOT NULL THEN RAISE EXCEPTION 'unknown concept names: %', missing; END IF;
END $$;

INSERT INTO game_def_action_concepts (action_id, concept_id)
SELECT a.id, c.id FROM _def d JOIN game_def_actions a ON a.code = d.code
  CROSS JOIN LATERAL unnest(d.concepts) n JOIN game_concepts c ON c.name = n
ON CONFLICT DO NOTHING;

-- complete: every defending concept is sorted (the attacking set pieces are not defending)
DO $$
DECLARE missing text;
BEGIN
  SELECT string_agg(c.name, ', ' ORDER BY c.name) INTO missing FROM game_concepts c
   WHERE (c.moment IN ('out_of_possession', 'to_defend')
          OR c.name IN ('defend-throw-in', 'press-their-throw', 'corner-zonal', 'corner-man', 'corner-edge-guard', 'set-the-wall'))
     AND NOT EXISTS (SELECT 1 FROM game_def_action_concepts x WHERE x.concept_id = c.id);
  IF missing IS NOT NULL THEN RAISE EXCEPTION 'defending concepts not in the catalogue: %', missing; END IF;
END $$;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — Defending tab', 'taxonomy', 'tab_defending', '🛡 Defending', 919, true, false),
 ('Football', 'Taxonomy — Defending intro', 'taxonomy', 'def_intro',
  'Everything a player can be doing when they have the ball, sorted by the principles of defence. Pressure, Cover, Balance and Recovery are the four states every outfield defender is in (one at a time); each has jobs, each job has actions. Every defending concept hangs under an action — none left over.', 920, true, false),
 ('Football', 'Taxonomy — Defending: basic', 'taxonomy', 'def_basic', 'Basic', 921, true, false),
 ('Football', 'Taxonomy — Defending: exotic', 'taxonomy', 'def_exotic', 'Exotic', 922, true, false),
 ('Football', 'Taxonomy — Defending: all', 'taxonomy', 'def_all', 'All', 923, true, false),
 ('Football', 'Taxonomy — Defending: role state', 'taxonomy', 'def_role', 'one of the four states', 924, true, false),
 ('Football', 'Taxonomy — Defending: not a state', 'taxonomy', 'def_not_role', 'not a state — {why}', 925, true, false),
 ('Football', 'Taxonomy — Defending: counts', 'taxonomy', 'def_counts', '{actions} actions · {basic} basic · {exotic} exotic · {concepts} concepts sorted · {books} book patterns', 926, true, false),
 ('Football', 'Taxonomy — Defending: no concept', 'taxonomy', 'def_no_concept', 'no concept yet', 927, true, false),
 ('Football', 'Taxonomy — Defending: unsorted', 'taxonomy', 'def_unsorted', '{n} defending concept(s) not yet in the catalogue: {names}', 928, true, false)
ON CONFLICT DO NOTHING;

COMMIT;
