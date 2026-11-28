-- 5049 (2026-11-28): the 21 generated machines are in the engine (Machines.gen.hpp + ai/concepts/Recognize, labels
-- only) → ⚙️ Built; their states that have a recognition rule → ⚙️; the rest stay ✏️ (in the C++ enum, never entered
-- yet). check_machine_sync.py: OK (37 machines, 161 states ⇄ the page, both ways).
BEGIN;
UPDATE game_machines SET status = 'engine',
       note = btrim(regexp_replace(note, ' ⚙️ Recognised in the game since 11/28[^.]*\.', '') || ' ⚙️ In the engine since 11/28 (generated; labels only — the jobs still move him).')
 WHERE engine_code IN ('ball_read','ip_team','ip_shape','rest_defence','support','receive','run','box_attack','carry','pass','shot','cross',
                       'back_line','block','press_trigger','intercept','box_defence','set_ours','set_theirs','off_ball','ball_action');
UPDATE game_machine_states SET status = 'engine' WHERE engine_code IN (
 'ball_read.open','ball_read.closed',
 'off_ball.hold','off_ball.press','off_ball.chase','off_ball.meet_pass','off_ball.mark','off_ball.attack_box','off_ball.run_line','off_ball.law_distance',
 'ball_action.short_pass','ball_action.ground_kick','ball_action.lofted_kick','ball_action.shot','ball_action.tackle','ball_action.dive',
 'ip_team.build_up','ip_team.circulate','ip_team.switch','ip_team.progress',
 'ip_shape.width_depth','ip_shape.build_shape','ip_shape.mid_shape',
 'rest_defence.stays_back','rest_defence.goes_forward','rest_defence.steps_up',
 'support.show_short','support.offer_wide','support.offer_behind','support.third_man','support.move_across',
 'receive.meeting','receive.opening_up','receive.set_back',
 'run.in_behind','box_attack.zone',
 'carry.drive','carry.beat_man','carry.protect','carry.commit_release',
 'pass.through_lines','pass.combination','shot.place','shot.distance','cross.cut_back','cross.early',
 'back_line.hold','back_line.step_up','back_line.drop','block.height','block.shift',
 'press_trigger.waiting','press_trigger.go','intercept.jump_loose','box_defence.crosser','box_defence.crosses',
 'set_ours.corner_target','set_ours.short','set_ours.free_kick','set_ours.throw',
 'set_theirs.ring','set_theirs.edge','set_theirs.wall','set_theirs.throw');
UPDATE game_machine_transitions t SET status = 'engine'
  FROM game_machine_states s WHERE t.to_state_id = s.id AND s.status = 'engine';
COMMIT;
