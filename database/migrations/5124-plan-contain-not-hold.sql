-- 5124: behind our line of engagement the plan is not HOLD — the presser CONTAINS: closes the man down at the
-- stand-off, no tackle until the ball crosses the line (mig 5095, owner 11/28). The gap card read a containing presser
-- as "did something else"; the plan now says pressure, the contain way.
UPDATE message_templates SET body = 'PRESSURE — contain, no tackle (behind our line of engagement)'
 WHERE kind = 'taxonomy' AND tier = 'hud_plan_hold';
