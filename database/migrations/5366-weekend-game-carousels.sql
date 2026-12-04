-- 5366 — 📸 Weekend games post as ONE carousel: ⚽ Game Announcements Wednesday noon (every team), ⚔️ men's
-- Starters & Bench Friday noon.  A weekend with a single game posts that game as a single Reel, at the same
-- time.  Weekday games (Mon–Fri) keep the 72 h / 24 h single posts of mig 5352.
--
-- Owner 12/04: "i am thinking of when there are like 8 games with women, men, youth etc. would that be too
-- many reels" · "so like wednesday game announcements then friday noon lineups (for men)" · "start for now on
-- always carousel if more than 1 game on weekend. weekday games would follow the 72/24 hour rule for posts" ·
-- "weekend is sat and sun not fri" · "weekday is mon to fri".
--
-- How: scripts/auto-game-posts.js reads fh_auto_game_carousels_due, opens the PUBLIC
-- #carousel/<post>/<match.team,…> page (no login — the same slides the 🎞 weekend slideshow draws), stores
-- each slide's still, leaves its beam clip as clip_src/clip_pad and marks the social_carousels row
-- scheduled; SocialController::checkScheduledCarousels converts the clips and publishes.
--   auto_game_post_policies.weekend_isodow / weekend_at   when the weekend batch posts (NULL = no batching)
--   weekend_live_from   a batch due before this never posts: this weekend's announcements already went out
--                       one by one this morning; its lineups (due today noon) go out on the first run.
BEGIN;

ALTER TABLE auto_game_post_policies
    ADD COLUMN IF NOT EXISTS weekend_isodow    smallint CHECK (weekend_isodow BETWEEN 1 AND 7),
    ADD COLUMN IF NOT EXISTS weekend_at        time,
    ADD COLUMN IF NOT EXISTS weekend_live_from timestamptz NOT NULL DEFAULT now();

UPDATE auto_game_post_policies p SET weekend_isodow = v.dow, weekend_at = v.at, weekend_live_from = v.live
  FROM (VALUES ('game_day', 3, time '12:00', now()),
               ('starters_bench', 5, time '12:00', timestamptz '2026-12-04 11:00 America/New_York')) AS v(name, dow, at, live)
  JOIN social_post_types pt ON pt.name = v.name
 WHERE p.post_type_id = pt.id;

-- Scheduled carousels (the scheduler publishes them) + a slide's clip waiting for conversion.
ALTER TABLE social_carousels ADD COLUMN IF NOT EXISTS scheduled_at timestamptz;
ALTER TABLE social_carousels DROP CONSTRAINT IF EXISTS social_carousels_status_check;
ALTER TABLE social_carousels ADD CONSTRAINT social_carousels_status_check
    CHECK (status IN ('draft', 'scheduled', 'publishing', 'posted', 'error'));
ALTER TABLE social_carousel_slides
    ADD COLUMN IF NOT EXISTS clip_src text,    -- file in images/posts, removed once converted
    ADD COLUMN IF NOT EXISTS clip_pad text;    -- RRGGBB letterbox colour

-- Runs: a carousel try is keyed by (post type, week), no single match.
ALTER TABLE auto_game_post_runs
    ALTER COLUMN match_id DROP NOT NULL,
    ALTER COLUMN team_id  DROP NOT NULL,
    ADD COLUMN IF NOT EXISTS week_start  date,
    ADD COLUMN IF NOT EXISTS carousel_id integer;
CREATE INDEX IF NOT EXISTS auto_game_post_runs_week ON auto_game_post_runs (post_type_id, week_start) WHERE week_start IS NOT NULL;

-- Single posts: only weekday games (Mon–Fri) when the post type batches its weekend.
CREATE OR REPLACE VIEW fh_auto_game_posts_due AS
SELECT m.id AS match_id, t.id AS team_id, e.id AS fh_event_id, pt.id AS post_type_id, pt.name AS post_type,
       pt.display_name, t.name AS team_name, e.opponent, e.kickoff_at,
       e.kickoff_at - p.hours_before * interval '1 hour' AS due_at
  FROM auto_game_post_policies p
  JOIN social_post_types pt ON pt.id = p.post_type_id
  JOIN fh_events e ON e.match_id IS NOT NULL AND e.kickoff_at IS NOT NULL
                  AND e.kickoff_at > now()
                  AND now() >= e.kickoff_at - p.hours_before * interval '1 hour'
                  AND e.kickoff_at - p.hours_before * interval '1 hour' >= p.live_from
                  AND (p.weekend_isodow IS NULL
                       OR extract(isodow FROM e.kickoff_at AT TIME ZONE 'America/New_York') BETWEEN 1 AND 5)
  JOIN matches m ON m.id = e.match_id AND m.cancelled_at IS NULL
                AND COALESCE(m.match_status_id, 1) NOT IN (4, 5)          -- cancelled, postponed
  JOIN teams t ON t.id IN (m.home_team_id, m.away_team_id) AND t.club_id = p.club_id
              AND (p.club_section_id IS NULL OR t.club_section_id = p.club_section_id)
 WHERE p.is_on
   AND NOT EXISTS (SELECT 1 FROM social_posts sp
                    WHERE sp.match_id = m.id AND sp.team_id = t.id AND sp.post_type_id = pt.id AND sp.status = 'posted')
   AND NOT EXISTS (SELECT 1 FROM auto_game_post_runs r
                    WHERE r.match_id = m.id AND r.team_id = t.id AND r.post_type_id = pt.id
                      AND r.started_at > now() - interval '2 hours')
   AND (SELECT count(*) FROM auto_game_post_runs r
         WHERE r.match_id = m.id AND r.team_id = t.id AND r.post_type_id = pt.id AND r.ok IS NOT TRUE) < 3;

-- Weekend batches due now: one row per (post type, week), its Sat/Sun games in kickoff order.
CREATE OR REPLACE VIEW fh_auto_game_carousels_due AS
WITH g AS (
  SELECT p.post_type_id, pt.name AS post_type, pt.display_name, p.weekend_live_from,
         m.id AS match_id, t.id AS team_id, e.id AS fh_event_id, t.name AS team_name, e.opponent, e.kickoff_at,
         date_trunc('week', e.kickoff_at AT TIME ZONE 'America/New_York')::date AS week_start,
         ((date_trunc('week', e.kickoff_at AT TIME ZONE 'America/New_York')
           + (p.weekend_isodow - 1) * interval '1 day' + p.weekend_at) AT TIME ZONE 'America/New_York') AS due_at
    FROM auto_game_post_policies p
    JOIN social_post_types pt ON pt.id = p.post_type_id
    JOIN fh_events e ON e.match_id IS NOT NULL AND e.kickoff_at IS NOT NULL AND e.kickoff_at > now()
                    AND extract(isodow FROM e.kickoff_at AT TIME ZONE 'America/New_York') IN (6, 7)
    JOIN matches m ON m.id = e.match_id AND m.cancelled_at IS NULL AND COALESCE(m.match_status_id, 1) NOT IN (4, 5)
    JOIN teams t ON t.id IN (m.home_team_id, m.away_team_id) AND t.club_id = p.club_id
                AND (p.club_section_id IS NULL OR t.club_section_id = p.club_section_id)
   WHERE p.is_on AND p.weekend_isodow IS NOT NULL
)
SELECT post_type_id, post_type, display_name, week_start, min(due_at) AS due_at,
       count(*) AS games, min(kickoff_at) AS first_kickoff,
       json_agg(json_build_object('match_id', match_id, 'team_id', team_id, 'fh_event_id', fh_event_id,
                                  'team_name', team_name, 'opponent', opponent, 'kickoff_at', kickoff_at)
                ORDER BY kickoff_at, match_id) AS slides
  FROM g
 WHERE now() >= due_at AND due_at >= weekend_live_from
 GROUP BY post_type_id, post_type, display_name, week_start
HAVING NOT EXISTS (SELECT 1 FROM social_carousels c
                    WHERE c.post_type_id = g.post_type_id AND c.week_start = g.week_start
                      AND c.status IN ('scheduled', 'publishing', 'posted'))
   AND NOT EXISTS (SELECT 1 FROM auto_game_post_runs r
                    WHERE r.post_type_id = g.post_type_id AND r.week_start = g.week_start
                      AND r.started_at > now() - interval '2 hours')
   AND (SELECT count(*) FROM auto_game_post_runs r
         WHERE r.post_type_id = g.post_type_id AND r.week_start = g.week_start AND r.ok IS NOT TRUE) < 3;

-- The card + slideshow wording is what Instagram shows — public, so the signed-out card page can read it.
UPDATE message_templates SET is_public = true WHERE kind IN ('social_post', 'weekend_slides') AND NOT is_public;

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'Social', v.label, 'auto_game_post', v.tier, v.body, false, v.so FROM (VALUES
  ('Auto weekend carousel failed — to-do title ({post}, {weekend})', 'todo_carousel_failed_title',
   'Post by hand: {post} carousel — weekend of {weekend}', 5),
  ('Auto weekend carousel failed — to-do body ({post}, {weekend}, {games}, {why})', 'todo_carousel_failed_body',
   'The automatic Instagram carousel did not go out: {post} for the weekend of {weekend} ({games}).' || E'\n' ||
   '- Why: {why}' || E'\n' || '- Open a game, ☰ → 🎞 Game Announcements / Lineups → Post.', 6)
) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates mt WHERE mt.kind = 'auto_game_post' AND mt.tier = v.tier);

COMMIT;
