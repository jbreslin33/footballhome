-- 5203: 📜 Delay = delay till help arrives, unless you have to deny the shot (owner 11/30: "for me delay means delay
-- till help arrives" · "unless you have to avoid the shot lol").  Words only.
BEGIN;
UPDATE game_play_principles
   SET aka = 'delay till help arrives; don''t press without the advantage; drop until we''re one up; partial libero; cover two; control and restraint; patience; never accept being outnumbered; delay the counter; recover and reorganise',
       definition = 'Delay till help arrives. Without the advantage — outnumbered, often the moment we lose it — don''t press: stay on your feet, goal-side, slow them and keep them in front while team-mates get back, until help arrives and we are one up at the ball, or the ball gives us the edge (a bad touch, a back to goal, a slow or square pass). Then pressure. One man against two does the same: stand between both, covering both, until help comes (the partial libero).',
       is_not = 'Not when he can shoot: in shooting range, Deny the shot comes first — close him down even without help. Not backing off forever, and not the first defender alone (that is Pressure).'
 WHERE code = 'delay';
COMMIT;
