-- 5295 (2026-12-02) — USASA Cup is over: nobody on team 939, and the pool
-- stops refilling it.
--
-- Owner 12/02: "please remove everone from usasa cup. its not live anymore
-- and we will choose new one next year".
--
-- Since mig 585 the fh_cup_pool_sync trigger mirrored every active player
-- on the cup_pool_teams (APSL 35, APSL Reserves 938, Liga 1 120) onto the
-- cup container team 939, and mig 586 put 939 on the RSVP board.  So:
--   1. cup_pool_teams emptied → the trigger finds no pool team and does
--      nothing (it stays in place; next year's cup = re-insert pool teams).
--   2. Every open team_persons row on 939 closed, removed_reason 'cup_ended'.
--      Past cup games, RSVPs and attendance are untouched.
--   3. teams.rsvp_board = false on 939 — off #rsvps / reminders.
-- Idempotent.
DELETE FROM cup_pool_teams;

UPDATE team_persons
   SET removed_at = now(), removed_reason = 'cup_ended'
 WHERE team_id = 939 AND removed_at IS NULL;

UPDATE teams SET rsvp_board = false WHERE id = 939 AND rsvp_board;
