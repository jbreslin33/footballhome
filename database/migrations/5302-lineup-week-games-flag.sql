-- 5302 (2026-12-02) — ⚠ On a player's box on the Game Center card: every game
-- he's in that week, with his role ("APSL start · Liga 1 bench"); starting two
-- blinks red; two games that overlap blink a bigger red CLASH.
--
-- Owner 12/02: "we need a flag label if like a plaeyr is starting liga 1 and
-- apsl. we need to show that on the graphic as a warning … even if the don't
-- overlap we try not to do that" · "if they over lap then its even bigger diff
-- warnign right?" · "i want it on card" · "in graphic" · "they should flash
-- blink red lol" · "on both" · "they should show apsl bench, apsl start, liga 1
-- bench, liga 1 start. on their card".
-- Live card only (the Instagram post is drawn with live:false → no notes).
-- Week = Mon–Sun of this game.  Data: GET /api/eligibility/week-games/:matchId.
BEGIN;

CREATE TABLE IF NOT EXISTS lineup_week_policy (
    id            int PRIMARY KEY CHECK (id = 1),
    overlap_hours numeric(4,1) NOT NULL
);
COMMENT ON TABLE lineup_week_policy IS
  'Game Center week-games flag (mig 5302): two games the same day whose kick-offs are under overlap_hours apart = CLASH.';
INSERT INTO lineup_week_policy (id, overlap_hours) VALUES (1, 3) ON CONFLICT (id) DO NOTHING;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side)
SELECT 'Eligibility', v.label, 'eligibility', v.tier, v.body, 880 + v.n, true
  FROM (VALUES
    (1, 'Card note: his role in a game this week ({team}, e.g. APSL) — starting',  'lineup_note_week_start', '{team} start'),
    (2, 'Card note: his role in a game this week ({team}) — on the bench',          'lineup_note_week_bench', '{team} bench'),
    (3, 'Card note: two of his games overlap in time ({team} = the other game, {time})', 'lineup_note_week_clash', 'CLASH {team} {time}')
  ) AS v(n, label, tier, body)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'eligibility' AND m.tier = v.tier);

INSERT INTO schema_migrations (filename) VALUES ('5302-lineup-week-games-flag.sql') ON CONFLICT DO NOTHING;
COMMIT;
