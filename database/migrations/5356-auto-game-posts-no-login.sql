-- 5356 — 📸 Auto game posts need no login (owner 12/04 "no login. it should not rely on player or coach etc.
-- but use what is there in the inheritance tree … the coach view and player view should inherit from a view
-- that has lineup pure").
--
-- scripts/auto-game-posts.js no longer drives a signed-in browser: it opens the public game card
-- (#card/<match>/<team>/<post>, LineupViewer — the base PlayerViewer/CoachViewer/AdminViewer now extend),
-- leaves the recorded clip beside the post and marks it scheduled; the backend scheduler publishes it
-- (SocialController::checkScheduledMatchPosts — which also makes the 📅 Schedule button's game posts go out).
-- So the "bot signed out" to-do copy from 5352 is gone, and the failure to-do no longer says "bot".
BEGIN;
DELETE FROM message_templates WHERE kind = 'auto_game_post' AND tier IN ('todo_signed_out_title', 'todo_signed_out_body');
COMMIT;
