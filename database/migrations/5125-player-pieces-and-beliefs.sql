-- 5125: which PIECES each player holds, and which BELIEFS he carries — and the engine reads them (docs/game-brains.md
-- §10, build step 4; owner 11/29 "continue"). Default: no rows = he holds every piece (the game plays exactly as before,
-- harness goldens unchanged). A piece with mastery 0 is one he does not hold; a belief takes away every piece it
-- NEGLECTS (game_belief_concepts effect 'neglects') — "defending is the back four's job" takes away close-down,
-- recover, counter-press and the 9 starting the press — unless a game_player_pieces row says he holds it anyway.
-- First piece the engine honours: CLOSE DOWN (concept 190). The presser who does not hold it does not go, and nobody
-- goes in his place — the owner's striker: "i have strikers just do nothing when cb has ball and they are supposed to
-- pressure". His instinct (his normal job: hold his spot) runs instead.
BEGIN;
CREATE TABLE IF NOT EXISTS game_player_pieces (
  team_id int NOT NULL REFERENCES game_demo_teams(id) ON DELETE CASCADE,
  shirt int NOT NULL,
  concept_id int NOT NULL REFERENCES game_concepts(id) ON DELETE CASCADE,
  mastery numeric(3,2) NOT NULL CHECK (mastery BETWEEN 0 AND 1),
  note text,
  PRIMARY KEY (team_id, shirt, concept_id)
);
CREATE TABLE IF NOT EXISTS game_player_beliefs (
  team_id int NOT NULL REFERENCES game_demo_teams(id) ON DELETE CASCADE,
  shirt int NOT NULL,
  belief_id int NOT NULL REFERENCES game_beliefs(id) ON DELETE CASCADE,
  PRIMARY KEY (team_id, shirt, belief_id)
);

-- What the engine reads: per man (ord = the roster order the game uses: lineup_slot, then shirt) the concepts he does
-- NOT hold.
CREATE OR REPLACE FUNCTION game_team_missing_pieces(p_team text)
RETURNS TABLE (ord int, shirt int, concept_id int) LANGUAGE sql STABLE AS $$
  WITH t AS (SELECT id FROM game_demo_teams WHERE name = p_team),
  roster AS (
    SELECT p.shirt, (row_number() OVER (ORDER BY p.lineup_slot NULLS LAST, p.shirt) - 1)::int AS ord
      FROM game_demo_players p JOIN t ON t.id = p.team_id),
  lost AS (
    SELECT pb.shirt, bc.concept_id FROM game_player_beliefs pb JOIN t ON t.id = pb.team_id
      JOIN game_belief_concepts bc ON bc.belief_id = pb.belief_id AND bc.effect = 'neglects'
    UNION
    SELECT pp.shirt, pp.concept_id FROM game_player_pieces pp JOIN t ON t.id = pp.team_id WHERE pp.mastery = 0)
  SELECT r.ord, r.shirt, l.concept_id FROM lost l JOIN roster r ON r.shirt = l.shirt
   WHERE NOT EXISTS (SELECT 1 FROM game_player_pieces pp JOIN t ON t.id = pp.team_id
                      WHERE pp.shirt = l.shirt AND pp.concept_id = l.concept_id AND pp.mastery > 0)
   ORDER BY r.ord, l.concept_id
$$;

INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, other_concepts, confidence, is_read, in_sim) VALUES
 ('piece_press_not_held', 'game/src/ai/DefendingBlock.cpp', 508, 'DefendingBlock::assignChaser', 'DefendingBlock', 'mig 5125', 'individual',
  'The man picked to press does not hold the close-down piece (game_player_pieces / a belief that neglects it): he does not go, and nobody goes in his place — his normal job runs instead.',
  'concept', 190, 'close-down', 'medium', false, true)
ON CONFLICT (code) DO NOTHING;
COMMIT;
