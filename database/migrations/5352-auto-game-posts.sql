-- 5352 — 📸 Game posts go to Instagram on their own: ⚽ Game Announcement 72 h before kickoff for every
-- team, ⚔️ Starters & Bench 24 h before kickoff for the men, whatever lineup is set by then.
--
-- Owner 12/04: "i think we should just automate game anoncments right? like do a game annoucnent how many
-- days out? then lineup one automatic too for men only" · "72 hours out we send game annoncement?" ·
-- "like whatever the lineup is we send it 24 hours out from kickoff?" · "all teams for game announcement.
-- men only for lineups" · "for men just post what lineup is there for lineup" · "it will be good enough" ·
-- "also test it out posting the mens game announcemnts for liga 1 and apsl as we are inside 72 hours right?"
--
-- How: scripts/auto-game-posts.js (systemd auto-game-posts.timer, every 10 min) reads fh_auto_game_posts_due,
-- opens each game's page in headless Chrome signed in as the owner (its own profile, ~/.fh-bot-chrome) and
-- presses the same 🚀 Post live a coach presses — same graphic, same caption, same collaborator ticks.  Every
-- try lands in auto_game_post_runs; a failure (or a signed-out bot) puts a to-do on the owner's list.
--   auto_game_post_policies  one row per post type: hours before kickoff, which section (NULL = every team),
--                            on/off, live_from (a game whose post fell due before this is never auto-posted —
--                            no back-fill burst; the announcement row starts 3 days back so this weekend's two
--                            men's games, already inside 72 h, post on the first run as asked).
--   Skips: cancelled / postponed games, a post already posted (by hand or by the bot), a try in the last 2 h,
--   three failures.  Change timing or scope with an UPDATE by migration.
BEGIN;

CREATE TABLE IF NOT EXISTS auto_game_post_policies (
    id              serial PRIMARY KEY,
    post_type_id    integer NOT NULL UNIQUE REFERENCES social_post_types(id),
    hours_before    numeric NOT NULL CHECK (hours_before > 0),
    club_id         integer NOT NULL,
    club_section_id integer REFERENCES club_sections(id),   -- NULL = every team of the club
    is_on           boolean NOT NULL DEFAULT true,
    live_from       timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS auto_game_post_runs (
    id           bigserial PRIMARY KEY,
    match_id     integer NOT NULL,
    team_id      integer NOT NULL,
    post_type_id integer NOT NULL REFERENCES social_post_types(id),
    fh_event_id  bigint,
    started_at   timestamptz NOT NULL DEFAULT now(),
    finished_at  timestamptz,
    ok           boolean,
    message      text
);
CREATE INDEX IF NOT EXISTS auto_game_post_runs_key ON auto_game_post_runs (match_id, team_id, post_type_id);

INSERT INTO auto_game_post_policies (post_type_id, hours_before, club_id, club_section_id, live_from)
SELECT pt.id, v.hours, 134, (SELECT id FROM club_sections WHERE name = v.section), now() + v.back
  FROM (VALUES ('game_day', 72, NULL, interval '-3 days'),
               ('starters_bench', 24, 'Mens', interval '0')) AS v(name, hours, section, back)
  JOIN social_post_types pt ON pt.name = v.name
ON CONFLICT (post_type_id) DO NOTHING;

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

-- 📸 its own to-do box (one category per box, mig 2215) for the bot's failures.
INSERT INTO todo_categories (name, icon, sort_order) VALUES ('Instagram auto-posts', '📸', 17)
ON CONFLICT (name) DO NOTHING;

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'Social', v.label, 'auto_game_post', v.tier, v.body, false, v.so FROM (VALUES
  ('Auto game post failed — to-do title ({post}, {team})', 'todo_failed_title', 'Post by hand: {post} — {team}', 1),
  ('Auto game post failed — to-do body ({post}, {team}, {opponent}, {kickoff}, {why})', 'todo_failed_body',
   'The automatic Instagram post did not go out: {post} for {team} vs {opponent} ({kickoff}).' || E'\n' ||
   '- Why: {why}' || E'\n' || '- Open the game, ☰ → 📸 Post to Instagram → 🚀 Post live.', 2),
  ('Auto game post bot signed out — to-do title', 'todo_signed_out_title', 'Sign the Instagram post bot back in', 3),
  ('Auto game post bot signed out — to-do body', 'todo_signed_out_body',
   'The automatic game posts are waiting: the bot''s browser is signed out.' || E'\n' ||
   '- Make yourself a magic link (#person → your 💬/✉ LINK) and save it as ~/.fh-bot-login-link on the server; the next run signs in with it and deletes the file.', 4)
) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates mt WHERE mt.kind = 'auto_game_post' AND mt.tier = v.tier);

COMMIT;
