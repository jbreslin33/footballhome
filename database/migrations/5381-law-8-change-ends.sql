-- 5381: ⚖️ Law 8.1 — the teams change ends at half-time (owner 12/05: "yes swap ends like real football").
-- Until now home attacked +x for the whole match: "team 0 attacks +x" was written inline in ~90 places (World, Brain,
-- defending block, possession, officials, concepts, server). Now one place says which end each side attacks —
-- core::World::attackSign / attackDir / ownGoalX / defenderOfEnd / attackerOfEnd — and every one of them asks it.
-- At half-time World::changeEnds swaps the signs and the players come back out at the other end where they stood,
-- turned half a turn about the centre mark (a side's left-back still on its left); the Brain turns each side's shape
-- with it (formation base.y is world y as the side attacks) and lets go of every spell, mark and run, as at kick-off.
-- The assistants keep their touchlines and halves. The measuring harness (fh-game-match) keeps the ends unless
-- GAME_CHANGE_ENDS=1: its ~140 statistics read "home attacks +x", and the field is symmetric, so play is the same.
BEGIN;

UPDATE game_ref_judgements
   SET cue_call = 'Half-time → the teams change ends and attack the other goals; the side that did not kick off the first half kicks off the second (World::changeEnds; the players come back out at the other end where they stood, turned about the centre mark).',
       status = 'wired'
 WHERE id = 48 AND code = 'change-ends';

INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, suggested, confidence, in_sim) VALUES
 ('law_change_ends', 'game/src/core/World.cpp', 2273, 'World::changeEnds', 'World', 'Law 8.1 (mig 5381)', 'team',
  'At half-time the teams change ends: each side''s attack sign flips and every man comes back out at the other end where he stood, turned half a turn about the centre mark.', 'unnamed', 'law-8-change-ends', 'high', true),
 ('shape_follows_the_ends', 'game/src/ai/Brain.cpp', 215, 'Brain::think', 'Brain', 'Law 8.1 (mig 5381)', 'team',
  'When the ends change, each side''s formation turns with its attack (left stays left as the side sees it) and every spell, mark and run is let go, as at kick-off.', 'unnamed', 'law-8-change-ends', 'high', true);

UPDATE game_taxonomy_categories
   SET gap = replace(gap, 'Law 10 not listed; teams never change ends;', 'Law 10 not listed;')
 WHERE code = 'laws';
COMMIT;
