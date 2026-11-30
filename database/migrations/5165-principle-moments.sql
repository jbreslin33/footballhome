-- 5165: principles in the FOUR MOMENTS of the game (owner 11/30: "for principles we should break them into the 4 phases … so we
-- can focus on the top defense ones, offense ones etc"). A principle can belong to more than one moment. Rule: attack → in
-- possession, defend → out of possession, both → both organisations; then the transitions where football puts them (the
-- first defender's jobs — delay, balance, concentration, depth — are also the first jobs when we lose it; penetration /
-- progress / finish / speed of play / width also when we win it; immediate regain and recovery runs only when we lose it;
-- counter-attacks only when we win it; rest-defence in possession and when we lose it). Change by migration.
BEGIN;
CREATE TABLE IF NOT EXISTS game_play_principle_moments (
  principle_id int NOT NULL REFERENCES game_play_principles(id) ON DELETE CASCADE,
  moment text NOT NULL REFERENCES game_moments(code),
  PRIMARY KEY (principle_id, moment));
-- the rule from the side
INSERT INTO game_play_principle_moments (principle_id, moment)
  SELECT p.id, m.moment FROM game_play_principles p
  CROSS JOIN LATERAL (VALUES ('in_possession'), ('out_of_possession')) m(moment)
  WHERE (p.side = 'attack' AND m.moment = 'in_possession') OR (p.side = 'defend' AND m.moment = 'out_of_possession') OR p.side = 'both'
ON CONFLICT DO NOTHING;
-- transitions only (not the organisations)
DELETE FROM game_play_principle_moments WHERE principle_id IN (SELECT id FROM game_play_principles WHERE code IN
  ('immediate-regain', 'x-recovery-run-recover-shape', 'x-counter-attack', 'x-counter-attack-after-regain', 'x-moment-attacking-transition', 'x-anticipate-transition'));
INSERT INTO game_play_principle_moments (principle_id, moment)
  SELECT p.id, v.moment FROM (VALUES
    ('immediate-regain', 'to_defend'), ('x-recovery-run-recover-shape', 'to_defend'),
    ('x-counter-attack', 'to_attack'), ('x-counter-attack-after-regain', 'to_attack'), ('x-moment-attacking-transition', 'to_attack'),
    ('x-anticipate-transition', 'to_attack'), ('x-anticipate-transition', 'to_defend'),
    -- also in a transition
    ('pressure', 'to_defend'), ('balance', 'to_defend'), ('compactness', 'to_defend'), ('cover', 'to_defend'), ('win-back', 'to_defend'),
    ('x-rest-defence', 'to_defend'),
    ('penetration', 'to_attack'), ('progress', 'to_attack'), ('finish', 'to_attack'), ('speed-of-play', 'to_attack'), ('width', 'to_attack'),
    ('x-four-phases-of-the-game', 'to_attack'), ('x-four-phases-of-the-game', 'to_defend')
  ) v(code, moment) JOIN game_play_principles p ON p.code = v.code
ON CONFLICT DO NOTHING;
-- rest-defence is set up while WE have the ball (not out of possession)
DELETE FROM game_play_principle_moments WHERE moment = 'out_of_possession' AND principle_id = (SELECT id FROM game_play_principles WHERE code = 'x-rest-defence');
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — principle moments all', 'taxonomy', 'pm_all', 'Every moment', 918, true, false),
 ('Football', 'Taxonomy — principle moments note', 'taxonomy', 'pm_note', 'The four moments of the game (UEFA, CONMEBOL and most federations frame it this way). A principle can sit in more than one; within each moment the most-named come first — the top of each list is that moment''s common ground.', 919, true, false);
COMMIT;
