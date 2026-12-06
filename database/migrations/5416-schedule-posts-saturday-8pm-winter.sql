-- 5416 (2026-12-06) — next week's schedule posts SATURDAY 8 PM (was Sunday
-- 8 PM), for the winter.
--
-- Owner 12/06: "so starting now saturday at 8pm will start the next week to
-- show." · "for winter" · "since temple games are saturday".  The winter
-- games (Temple) are on Saturdays, so the week is done by Saturday night
-- and Monday's practices are the next thing.
--
-- The rule is a row, never an UPDATE (mig 334): latest effective_from ≤
-- today wins.  The weekday-game notice (mig 603/627, 7 days) carries over.
-- Going back to Sunday in the spring = another row (or "Change the rule"
-- on the 📅 Calendar's release strip).

INSERT INTO schedule_release_policies (club_id, club_section_id, cutover_weekday, cutover_time, time_zone, effective_from, weekday_game_notice_days)
SELECT p.club_id, p.club_section_id, 6, '20:00', p.time_zone, DATE '2026-12-06', p.weekday_game_notice_days
  FROM schedule_release_policies p
 WHERE p.id = 2
ON CONFLICT (club_id, COALESCE(club_section_id, 0), effective_from) DO UPDATE
   SET cutover_weekday = EXCLUDED.cutover_weekday, cutover_time = EXCLUDED.cutover_time,
       weekday_game_notice_days = EXCLUDED.weekday_game_notice_days;
