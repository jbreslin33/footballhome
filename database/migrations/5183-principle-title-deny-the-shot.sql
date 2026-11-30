-- 5183: owner 11/30 — "for 5. instead of protect the goal is it avoid the shot?" · "yes deny the shot". The title
-- changes to the coachable action; the old name stays on the card as another name (aka). Code stays protect-goal.
UPDATE game_play_principles
   SET title = 'Deny the shot',
       aka = 'protect our goal; proteger la portería; prevent goals; block the shot',
       definition = 'Get between the ball and the goal, block the shooting line, and never let a free shot off.'
 WHERE code = 'protect-goal';
