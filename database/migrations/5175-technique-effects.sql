-- 5175: R3 redesigned (11/30). The first R3 scaled each kick's aim/power error by the kicker's technique rating and moved
-- nothing (every kick's error x0.25..x3 -> completion 75.4..73.8 %): in our engine a pass is won or lost by the choice —
-- the passes he forces that the race read says they win — not the strike. So a technique rating now acts on the choice:
-- game_technique_effects says what a rating does; the engine (GameServer::applyTechniqueEffects -> Possession
-- [behaviour: poss_pass_risk_rating]) scales how often that passer still plays a pass the read says they win.
-- scale = 1 + per_point x (rating - 50), clamped to [1 + delta_min, 1 + delta_max]; rows on one effect multiply.
-- Rows ship at per_point 0 (plumbed, moves nothing) until fitted to the real between-player spread — as game_rating_effects.
CREATE TABLE IF NOT EXISTS game_technique_effects (
    technique_id smallint NOT NULL REFERENCES game_techniques(id),
    effect       text     NOT NULL CHECK (effect IN ('risk_ground', 'risk_high')),
    per_point    numeric  NOT NULL DEFAULT 0,
    delta_min    numeric,
    delta_max    numeric,
    note         text     NOT NULL,
    PRIMARY KEY (technique_id, effect)
);

INSERT INTO game_technique_effects (technique_id, effect, per_point, delta_min, delta_max, note)
SELECT t.id, v.effect, 0, -0.9, 2.0, v.note
  FROM (VALUES
    ('pass-driven-medium', 'risk_ground', 'his ground passing: how often he still plays a ground pass the read says they cut out (negative per_point = a better passer forces fewer)'),
    ('pass-lofted-long',   'risk_high',   'his long high ball: how often he still plays a high pass the read says they win (negative per_point = a better passer forces fewer)')
  ) AS v(code, effect, note)
  JOIN game_techniques t ON t.code = v.code
ON CONFLICT (technique_id, effect) DO NOTHING;

INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, concept_id, confidence, is_read, in_sim)
SELECT 'poss_pass_risk_rating', 'game/src/ai/Possession.cpp', 452, 'OnBall', 'OnBall', 'R3 11/30', 'individual',
       'His own passing: his ground / long-ball technique rating scales how often he still plays a pass the race read says they win (game_technique_effects; strength 0 until fitted = everyone x1).',
       status, concept_id, 'medium', false, true
  FROM game_engine_behaviours WHERE code = 'poss_pass_risk_gate'
ON CONFLICT DO NOTHING;
