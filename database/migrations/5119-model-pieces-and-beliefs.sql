-- 5119: game models as arrays of PIECES that point at classes, and players' BELIEFS about defending
-- (docs/game-brains.md §10b; owner 11/29: "an array of pointers to concepts or prob better yet classes" · Simeone "has
-- a whole book in the library db on one of his defenses 442. that is like a game model for his def" · beliefs "yes lol
-- there are prob more too" · "this will change the engine and db prob but that is ok").
-- No engine change: the game plays exactly as before.
BEGIN;

-- A PIECE = one rule of a model: in this situation, this player does this. It points at the class (game_concepts)
-- it is an instance of, and at its source (a library book pattern: its situation, trigger, outcome, roles, error
-- cases) — or carries its own words when a coach writes it. concept_id NULL = no class for it yet (a gap to build).
CREATE TABLE IF NOT EXISTS game_model_pieces (
  id serial PRIMARY KEY,
  model_id int NOT NULL REFERENCES game_models(id) ON DELETE CASCADE,
  concept_id int REFERENCES game_concepts(id) ON DELETE SET NULL,
  pattern_id int REFERENCES coaching_book_patterns(id) ON DELETE CASCADE,
  title text, situation text, trigger_text text, action text, vs_formation text,
  sort_order int NOT NULL DEFAULT 0,
  CHECK (pattern_id IS NOT NULL OR title IS NOT NULL),
  UNIQUE (model_id, pattern_id)
);

-- Simeone's defensive model = his library book (book 6, "Diego Simeone Defending Tactics"): one piece per pattern,
-- pointing at the pattern's main concept.
INSERT INTO game_model_pieces (model_id, concept_id, pattern_id, sort_order)
SELECT (SELECT id FROM game_models WHERE name = 'Simeone — Atlético Madrid'),
       (SELECT x.concept_id FROM coaching_book_pattern_concepts x WHERE x.pattern_id = p.id AND x.is_main LIMIT 1),
       p.id, p.sort_order
  FROM coaching_book_patterns p
 WHERE p.book_id = (SELECT id FROM coaching_books WHERE title = 'Diego Simeone Defending Tactics')
ON CONFLICT (model_id, pattern_id) DO NOTHING;

DO $$
BEGIN
  IF (SELECT count(*) FROM game_model_pieces WHERE model_id = (SELECT id FROM game_models WHERE name = 'Simeone — Atlético Madrid')) <> 95
  THEN RAISE EXCEPTION 'expected 95 Simeone pieces'; END IF;
END $$;

-- A BELIEF = what a player thinks defending IS. It decides what he looks at and what he reaches for.
-- verdict: error = wrong under any coach (against football itself) · model = right or wrong depending on the coach's
-- model (a mismatch, not a bad player) · sound = right anywhere.
CREATE TABLE IF NOT EXISTS game_beliefs (
  id serial PRIMARY KEY,
  code text NOT NULL UNIQUE,
  moment text NOT NULL DEFAULT 'out_of_possession',
  belief text NOT NULL,       -- in his words
  does text NOT NULL,         -- what it makes him do
  ignores text NOT NULL,      -- what he stops looking at
  verdict text NOT NULL CHECK (verdict IN ('error', 'model', 'sound')),
  sort_order int NOT NULL DEFAULT 0
);
-- which classes a belief makes him overuse, neglect, or use (what the engine will read when beliefs drive choices)
CREATE TABLE IF NOT EXISTS game_belief_concepts (
  belief_id int NOT NULL REFERENCES game_beliefs(id) ON DELETE CASCADE,
  concept_id int NOT NULL REFERENCES game_concepts(id) ON DELETE CASCADE,
  effect text NOT NULL CHECK (effect IN ('overuses', 'neglects', 'uses')),
  PRIMARY KEY (belief_id, concept_id)
);

CREATE TEMP TABLE _b (sort int, code text, belief text, does text, ignores text, verdict text, over text[], neglect text[], uses text[]) ON COMMIT DROP;
INSERT INTO _b VALUES
 (10, 'win_the_ball', 'Defending = win the ball.', 'Dives in, gets beaten, gives fouls away.', 'Whether he should wait: support, the angle, the touchline.', 'error',
  '{tackle-timing,close-down}', '{restraint,jockey-angle,delay,engage-or-contain}', '{}'),
 (20, 'dont_let_him_past', 'Defending = don''t let him past.', 'Contains well, never wins it; backs off into the box.', 'The moment to tackle; a mate coming to double up.', 'model',
  '{restraint,delay}', '{tackle-timing,double-team,press-the-bad-touch}', '{}'),
 (30, 'my_man', 'Defending = my man.', 'Follows him anywhere, leaves holes behind him.', 'The space he leaves; the man running into it.', 'model',
  '{track-the-runner,follow-the-dropper}', '{hand-over-man,balance,compact-block}', '{}'),
 (40, 'my_position', 'Defending = stay in my position.', 'Never helps; watches the man go past his mate.', 'His mate who needs cover; the ball near him.', 'model',
  '{line-hold}', '{cover,double-team,fill-fullback-space}', '{}'),
 (50, 'back_fours_job', 'Defending is the back four''s job.', 'Forwards walk when the ball is lost; nobody presses their centre-backs.', 'That he is the nearest man to their ball.', 'error',
  '{}', '{close-down,recover,counter-press,nine-starts-press}', '{}'),
 (60, 'get_behind_the_ball', 'Defending = get behind the ball.', 'Drops every time; fine until the team needs a press.', 'The chance to win it high; the trigger.', 'model',
  '{recover,compact-block}', '{counter-press,press-as-unit,lateral-pass-trigger}', '{}'),
 (70, 'follow_the_ball', 'Defending = go where the ball is.', 'Ball-watches; loses his man; the runner arrives behind him.', 'His man; his shoulder.', 'error',
  '{close-down}', '{scan-defending,face-the-play,track-the-runner,balance}', '{}'),
 (80, 'be_physical', 'Defending = be physical, tackle hard.', 'Fouls, cards, penalties.', 'Body shape and timing.', 'error',
  '{shoulder-charge,tackle-timing}', '{restraint,side-on-jockey}', '{}'),
 (90, 'just_run_back', 'Defending = just run back.', 'Sprints at his own goal instead of to his spot or his man; arrives in the wrong place.', 'Where his spot is; who is free.', 'error',
  '{recover}', '{find-your-man,chain-recover,screen-transition}', '{}'),
 (100, 'keeper_will_save_it', 'The keeper will save it.', 'Doesn''t block, doesn''t follow the runner into the box.', 'The shot line; the man at the far post.', 'error',
  '{}', '{block-shot-line,defend-the-cross,guard-cutback-zone}', '{}'),
 (110, 'line_will_catch_him', 'The line will catch him offside.', 'Stops and appeals instead of tracking the runner.', 'The man who timed it; the mate playing him on.', 'error',
  '{offside-trap}', '{track-the-runner}', '{}'),
 (120, 'wait_for_his_mistake', 'Defending = wait for him to make a mistake.', 'Passive; never presses; gives the passer all day.', 'The trigger; the bad touch.', 'model',
  '{delay,compact-block}', '{close-down,press-the-bad-touch,lateral-pass-trigger}', '{}'),
 (130, 'foul_if_beaten', 'If he gets past, foul him.', 'Tactical fouls every time; cards.', 'Recovering goal-side; the cover behind him.', 'model',
  '{tactical-foul}', '{recover}', '{}'),
 (140, 'point_and_shout', 'Defending = tell the others where to go.', 'Points and shouts instead of moving himself.', 'His own job.', 'error',
  '{call-line,call-squeeze}', '{cover,recover}', '{}'),
 (150, 'protect_our_goal_together', 'Defending = protect our goal together.', 'Stays compact, covers his mate, balances the far side.', '—', 'sound',
  '{}', '{}', '{compact-block,cover,balance}'),
 (160, 'stop_him_then_win_it', 'First stop him going forward, then win it.', 'Delays, shows him one way, tackles when the ball is exposed.', '—', 'sound',
  '{}', '{}', '{delay,jockey-angle,tackle-timing}'),
 (170, 'ball_and_man', 'Always see the ball and my man.', 'Open body, checks his shoulder, never lost.', '—', 'sound',
  '{}', '{}', '{face-the-play,scan-defending}');

DO $$
DECLARE missing text;
BEGIN
  SELECT string_agg(n, ', ') INTO missing FROM (SELECT DISTINCT unnest(over || neglect || uses) n FROM _b) x
   WHERE NOT EXISTS (SELECT 1 FROM game_concepts c WHERE c.name = x.n);
  IF missing IS NOT NULL THEN RAISE EXCEPTION 'unknown concept names: %', missing; END IF;
END $$;

INSERT INTO game_beliefs (code, belief, does, ignores, verdict, sort_order)
SELECT code, belief, does, ignores, verdict, sort FROM _b ON CONFLICT (code) DO NOTHING;
INSERT INTO game_belief_concepts (belief_id, concept_id, effect)
SELECT b.id, c.id, e.effect FROM _b d JOIN game_beliefs b ON b.code = d.code
  CROSS JOIN LATERAL (SELECT unnest(d.over) n, 'overuses' effect UNION ALL SELECT unnest(d.neglect), 'neglects' UNION ALL SELECT unnest(d.uses), 'uses') e
  JOIN game_concepts c ON c.name = e.n
ON CONFLICT DO NOTHING;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — Defending view: catalogue', 'taxonomy', 'def_v_catalogue', '📋 Catalogue', 931, true, false),
 ('Football', 'Taxonomy — Defending view: models', 'taxonomy', 'def_v_models', '🧩 Game models', 932, true, false),
 ('Football', 'Taxonomy — Defending view: beliefs', 'taxonomy', 'def_v_beliefs', '💭 Beliefs', 933, true, false),
 ('Football', 'Taxonomy — Defending models lead', 'taxonomy', 'def_models_lead', 'A game model is the coach''s perfect game, made of pieces: in this situation, this player does this. Each piece points at a class — the football idea it is an instance of. A piece with no class is one we have not built yet.', 934, true, false),
 ('Football', 'Taxonomy — Defending models counts', 'taxonomy', 'def_models_counts', '{pieces} pieces · point at {classes} classes · {built} of them in the engine · {nobuilt} not yet · {none} with no class', 935, true, false),
 ('Football', 'Taxonomy — Defending models none', 'taxonomy', 'def_models_none', 'No pieces yet. Simeone''s model came from his library book; other models fill the same way.', 936, true, false),
 ('Football', 'Taxonomy — piece when', 'taxonomy', 'def_piece_when', 'When', 937, true, false),
 ('Football', 'Taxonomy — piece so', 'taxonomy', 'def_piece_so', 'So', 938, true, false),
 ('Football', 'Taxonomy — piece vs', 'taxonomy', 'def_piece_vs', 'vs {f}', 939, true, false),
 ('Football', 'Taxonomy — piece class built', 'taxonomy', 'def_piece_built', 'in the engine', 940, true, false),
 ('Football', 'Taxonomy — piece class not built', 'taxonomy', 'def_piece_notbuilt', 'not in the engine yet', 941, true, false),
 ('Football', 'Taxonomy — piece no class', 'taxonomy', 'def_piece_noclass', 'no class yet', 942, true, false),
 ('Football', 'Taxonomy — piece other category', 'taxonomy', 'def_piece_other', 'Not sorted', 943, true, false),
 ('Football', 'Taxonomy — beliefs lead', 'taxonomy', 'def_beliefs_lead', 'What a player thinks defending IS decides what he looks at and what he reaches for. Two kinds of wrong: wrong under any coach, and wrong only against this coach''s model — a mismatch, not a bad player.', 944, true, false),
 ('Football', 'Taxonomy — belief verdict error', 'taxonomy', 'def_verdict_error', 'Wrong anywhere', 945, true, false),
 ('Football', 'Taxonomy — belief verdict model', 'taxonomy', 'def_verdict_model', 'Depends on the coach', 946, true, false),
 ('Football', 'Taxonomy — belief verdict sound', 'taxonomy', 'def_verdict_sound', 'Sound', 947, true, false),
 ('Football', 'Taxonomy — belief does', 'taxonomy', 'def_belief_does', 'Does', 948, true, false),
 ('Football', 'Taxonomy — belief ignores', 'taxonomy', 'def_belief_ignores', 'Stops seeing', 949, true, false),
 ('Football', 'Taxonomy — belief overuses', 'taxonomy', 'def_belief_overuses', 'Overuses', 950, true, false),
 ('Football', 'Taxonomy — belief neglects', 'taxonomy', 'def_belief_neglects', 'Neglects', 951, true, false),
 ('Football', 'Taxonomy — belief uses', 'taxonomy', 'def_belief_uses', 'Uses', 952, true, false);

COMMIT;
