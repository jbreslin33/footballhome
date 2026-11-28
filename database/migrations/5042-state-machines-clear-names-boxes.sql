-- 5042 (2026-11-28): 🔀 State machines tab — one box per machine, tables tiled across the screen (owner 11/28:
-- "each state machine in a table … fit as many across as screen allows" · "each machine in its own box" ·
-- "more visual separation" · "clear names for each machine and desc"). Every machine gets a plain name and a
-- one-line description: the question it answers + when it is awake. Engine file names stay in engine_code.
BEGIN;
UPDATE game_machines m SET title = v.title, note = v.note FROM (VALUES
 ('possession-read',        'Whose ball is it?',                       'His own read of who has the ball — what he has seen or heard, not the truth, so players switch at different moments. Always awake.'),
 ('ball-read',              'Is the ball open or closed?',             'Can the man on the ball play forward freely, or is he under pressure? Everyone reads it, for both sides. Always awake.'),
 ('eyes',                   'Where is he looking?',                    'The ball, his man, or both at once. Always awake, alongside his job.'),
 ('team-phase',             'Team phase (a summary, nobody obeys it)', 'How many of the eleven think it is ours, theirs, just won, just lost or a set piece — for the viewer and analysis only. A team has no brain.'),
 ('player-job',             'What is his job right now?',              'Exactly one job at a time: on the ball, support, receive, run, mark, press, cover, recover… Every other machine sits inside one of these jobs.'),
 ('decisions-on_ball',      'On the ball: what does he do with it?',   'Pass, carry, shoot, cross, clear or take the restart. Awake while he has the ball.'),
 ('decisions-hold_block',   'Holding the shape: hold or stand off?',   'Hold his spot in the defensive shape, or stand back the distance the Laws require at a restart. Awake in the Hold-shape job.'),
 ('decisions-keeper',       'Keeper: where and what?',                 'Set his position on the ball line, dive, or kick it long. Awake for the goalkeeper.'),
 ('engine-marking_scheme',  'Who is he marking?',                      'His direct opponent, a zone, or he is the free man at the back. Awake whenever they have the ball.'),
 ('marking-steps',          'Marking his man: which step?',            'Pick him up, stand right on him, track his run, follow him in, pass him on, jump the pass, stop him turning, contain him. Awake while he marks.'),
 ('engine-cover_shadow',    'Which pass is he hiding?',                'The opponent he keeps behind him in his shadow, and pressing along that lane. Awake whenever they have the ball.'),
 ('engine-pressing_distance','Is he close enough to press his man?',   'Inside the distance from which he can reach his man before a pass arrives — or stepping in to get there. Awake whenever he has a man and they have the ball.'),
 ('engine-recover',         'Getting back goal-side',                  'He is on the wrong side of the ball or his man and is running back. Awake while he recovers.'),
 ('engine-press',           'Pressing the man on the ball',            'Approaching the ball carrier, then arriving on him. Awake for the one presser.'),
 ('press-phases',           'Press: approach or arrival?',             'First the run in, then the last few metres; after that the Duel takes over. Awake while he presses.'),
 ('press-approach',         'Press: how does he run in?',              'Straight and fast, curved to hide a pass, or from the carrier''s blind side. Awake on the approach.'),
 ('press-arrival',          'Press: how does he arrive?',              'Stop short, show him one way, follow through into the tackle, step to the shot. Awake in the last few metres.'),
 ('duel-ways',              '1v1: how does he win it?',                'On the man with the ball: contain, run with him, stay on his feet, tackle, shoulder to shoulder, block the path. Awake when he is on the carrier.'),
 ('engine-loose_ball',      'Loose ball: is it his to go for?',        'The nearest player goes; the rest do not. Awake when nobody has the ball.'),
 ('engine-double_team',     'Second man in the trap',                  'He joins the presser on the carrier — on the touchline, or when the carrier faces his own goal. Awake when the trap is on.'),
 ('engine-cover',           'Covering the presser',                    'He stands behind the presser in case he is beaten, and fills the space others leave. Awake when a team-mate presses near him.'),
 ('ip-team-ways',           'Our ball: how are we moving it?',         'Build out from the back, bait the press, circulate then strike, switch, overload one side… one way at a time. Each player reads it from the plan and the calls.'),
 ('ip-shape',               'Our ball: where does he stand?',          'His spot in the in-possession shape: width, depth, the pivots, the centre-backs splitting. Each player reads it from the plan.'),
 ('rest-defence',           'Our ball: is he one who stays back?',     'Who holds behind the ball so a loss does not become a counter. Each player reads it from the plan.'),
 ('support-ways',           'Support: how does he offer?',             'Off the ball near the ball: check in, find the pocket, overlap, underlap, give width, the third man… one way at a time. Awake in the Support job.'),
 ('receive-ways',           'Receiving: how does he take it?',         'Check the shoulder, open up on the half-turn, meet it, let it run, first touch into space, lay it off. Awake in the Receive job.'),
 ('run-ways',               'Running in behind: which run?',           'Blind side, the channel, behind the full-back, drop then spin, the decoy, staying onside. Awake in the Run job.'),
 ('box-ways',               'Attacking the box: where and when?',      'Three runners to three zones, the late arrival, timing it. Awake in the Attack-the-box job.'),
 ('carry-ways',             'Carrying: how does he take it on?',       'Beat his man, cut inside, change pace, shield it, keep it under pressure, commit the defender then pass. Awake while he carries.'),
 ('pass-ways',              'Passing: which pass?',                    'Disguise, the pause, timing the release, the wall pass, the third man, splitting pressers, the final ball. Awake when he passes.'),
 ('shot-ways',              'Shooting: which shot?',                   'Place it, or shoot from distance. Awake when he shoots.'),
 ('cross-ways',             'Crossing: which cross?',                  'Byline then cut back, or pick the cross. Awake when he crosses.'),
 ('back-line',              'Their ball: does the line step, hold or drop?', 'Hold the line, push up together, step for offside, step on a covered ball, drop on an open ball. Each defender reads it from the plan and the calls.'),
 ('block-ways',             'Their ball: how high and how tight?',     'Where we engage, how compact, how we shift and tilt, where we show them. Each player reads it from the plan.'),
 ('press-triggers',         'Their ball: is it time to press?',        'The triggers everyone jumps on together — the 9 goes, a pass to the full-back, their pivot dropping in. Each player reads it from the plan and the calls.'),
 ('intercept-ways',         'Intercepting: how does he get it?',       'Jump the loose pass, or squeeze the receiver from behind. Awake in the Intercept job.'),
 ('box-defence',            'Defending our box: what is his job?',     'Win the box on crosses, own the penalty spot, close the crosser, guard the cut-back, block the shot. Awake when the ball is near our box.'),
 ('lose-team',              'Just lost it: counter-press or drop?',    'The first seconds after we lose it: win it straight back, block the lanes, collapse the centre, or drop. Each player reads it from the plan and the calls.'),
 ('lose-ways',              'Just lost it: what does he do?',          'Delay, screen, stop the counter at source, find his man, survive 1v2. Awake in the first seconds after the loss.'),
 ('win-ways',               'Just won it: strike or keep?',            'Strike within seconds, make the pitch big, run into the empty flank — or escape and keep it. Awake in the first seconds after the regain.'),
 ('set-ours',               'Our set piece: what is his part?',        'Corners, free kicks, throw-ins: target, blocker, screen, short option, second phase. Awake at our restarts.'),
 ('set-theirs',             'Their set piece: what is his part?',      'The ring, the edge of the box, the wall, defending the throw. Awake at their restarts.')
) v(code, title, note) WHERE m.code = v.code;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy of Football — state machines: column state', 'taxonomy', 'sm_col_state', 'State', 793, true, false),
 ('Football', 'Taxonomy of Football — state machines: column more', 'taxonomy', 'sm_col_more', 'Card · opens', 794, true, false);
COMMIT;
-- (same day) the "inside" line reads as where the machine runs, now that titles are questions
UPDATE message_templates SET body = '↳ runs inside “{s}” · {m}' WHERE kind = 'taxonomy' AND tier = 'sm_inside';
