-- 5384: ⚖️ Law 12 — Fouls and Misconduct, first slice: cautions and sending-offs (logical order: Laws 1-4, 7, 8, 10
-- done; 9 and 11 were wired; 12 next). Before, a foul was a free kick and nothing else: no card was ever shown.
-- 12.1 each foul the engine calls is now careless (the free kick alone), reckless (a caution) or with excessive force
-- (a sending-off), at the real shares of fouls carded — StatsBomb PL 15/16, 382 matches, 9,512 fouls: 1,015 cautions
-- + 25 second cautions = 1,040 (10.9 %), 29 straight reds (0.3 %); a second caution in the match sends the man off.
-- 12.4 the man sent off leaves the field (World::dismiss): no intents, out of every count, line and reach (each loop
-- over the men in the World, the officials and the brains skips him, World::sentOff); a sending-off stops play (12.4: no advantage for serious foul
-- play or a second caution — the clear goal chance it excepts is not read yet). A keeper sent off: the outfielder nearest his goal takes the gloves (no substitutes yet —
-- Law 3's replacement keeper waits on them). Law 3.1: a side below seven → the match is abandoned.
-- NOT YET (listed): the man-short side's reshuffle (it keeps its shape a man short); denying an obvious goal-scoring
-- opportunity and stopping a promising attack judged from the play (inside the carded shares for now); handball
-- (our outfielders never use their hands); dissent and the other misconduct (StatsBomb "Bad Behaviour": 188 cautions,
-- 5 reds); team officials' cards. Checked 12/05 against https://www.theifab.com/laws/latest/fouls-and-misconduct/.
BEGIN;

UPDATE game_ref_laws SET status = 'partial' WHERE id = 12 AND number = 12;

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
SELECT 12, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
       'IFAB Laws of the Game, Law 12 Fouls and Misconduct (12.1 direct free kick … 12.4 disciplinary action, 12.5 restart), https://www.theifab.com/laws/latest/fouls-and-misconduct/ — read 12/05', true
 WHERE NOT EXISTS (SELECT 1 FROM game_ref_law_sources WHERE law_id = 12);

INSERT INTO game_model_params (owner, code, param, value, unit, note) VALUES
 ('physics', 'foul', 'p_caution', 0.109, '',
  'Law 12.4: of the fouls the engine calls, the share that are reckless — a caution (the second caution of a match included, which sends him off). StatsBomb PL 15/16, 382 matches: 1,015 yellow + 25 second yellow of 9,512 fouls committed. Mig 5384.'),
 ('physics', 'foul', 'p_sending_off', 0.003, '',
  'Law 12.4: of the fouls the engine calls, the share with excessive force (or denying an obvious goal-scoring opportunity) — a straight sending-off. StatsBomb PL 15/16: 29 red cards of 9,512 fouls committed. Mig 5384.');

UPDATE game_ref_judgements
   SET cue_call = 'A foul → careless: the free kick alone; reckless: and a caution; excessive force: and a sending-off. Ours at the real shares of fouls carded (World::tickTackles; StatsBomb PL 15/16 10.9 % cautioned, 0.3 % sent off).',
       status = 'wired'
 WHERE id = 5 AND code = 'foul-careless-reckless-excessive';

UPDATE game_ref_judgements
   SET cue_call = 'Reckless challenge, persistent offences, dissent, stopping a promising attack → yellow; a second yellow → sent off; serious foul play, denying an obvious goal-scoring opportunity → red. Ours: the foul''s caution or red at the real shares, the second caution sends him off, he leaves the field, play stopped. Judged from the play (DOGSO, SPA), dissent: not yet.',
       status = 'wired'
 WHERE id = 9 AND code = 'caution-sending-off';

UPDATE game_ref_judgements
   SET cue_call = 'A player sent off before kick-off may be replaced; after it, not — his side plays a man short. Ours: no one replaces him (no substitutes); a keeper sent off → the outfielder nearest his goal takes the gloves; fewer than seven → abandoned.',
       status = 'wired'
 WHERE id = 25 AND code = 'sent-off-replacement';

INSERT INTO game_engine_behaviours (code, file, line, symbol, class_name, tag, who, what, status, suggested, confidence, in_sim) VALUES
 ('law_foul_severity', 'game/src/core/World.cpp', 378, 'World::tickTackles', 'World', 'Law 12.1 (mig 5384)', 'individual',
  'Each foul is careless (the free kick alone), reckless (a caution) or with excessive force (a sending-off), at the real shares of fouls carded.', 'unnamed', 'law-12-misconduct', 'high', true),
 ('law_caution', 'game/src/core/World.cpp', 2457, 'World::caution', 'World', 'Law 12.4 (mig 5384)', 'individual',
  'The referee cautions the man: a yellow card, kept for the match.', 'unnamed', 'law-12-misconduct', 'high', true),
 ('law_second_caution', 'game/src/core/World.cpp', 2463, 'World::caution', 'World', 'Law 12.4 (mig 5384)', 'individual',
  'A second caution in the same match: the man is sent off.', 'unnamed', 'law-12-misconduct', 'high', true),
 ('law_sent_off_leaves', 'game/src/core/World.cpp', 2476, 'World::dismiss', 'World', 'Law 12.4 (mig 5384)', 'individual',
  'A man sent off leaves the field and takes no further part: his side plays on a man short.', 'unnamed', 'law-12-misconduct', 'high', true),
 ('law_keeper_sent_off', 'game/src/core/World.cpp', 2488, 'World::dismiss', 'World', 'Law 3/12 (mig 5384)', 'team',
  'The goalkeeper sent off: the outfielder nearest his goal takes the gloves (one of the players must be the goalkeeper; no substitutes).', 'unnamed', 'law-12-misconduct', 'high', true),
 ('law_abandoned_below_seven', 'game/src/core/World.cpp', 2500, 'World::dismiss', 'World', 'Law 3.1 (mig 5384)', 'team',
  'A side left with fewer than seven: the match may not continue — abandoned.', 'unnamed', 'law-12-misconduct', 'high', true);

-- The words on the game page (frontend/js/game/client.js say()): the cards and an abandoned match.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'game_play', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Game card — caution',         'ev_caution',        '🟨 Caution — {name}', 32),
    ('Game card — second caution',  'ev_second_caution', '🟨🟥 Second caution — {name} is sent off', 33),
    ('Game card — sending-off',     'ev_sending_off',    '🟥 Sent off — {name}', 34),
    ('Game — match abandoned',      'ev_abandoned',      'MATCH ABANDONED — a side has fewer than seven', 35)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'game_play' AND m.tier = v.tier);

UPDATE game_taxonomy_categories
   SET gap = replace(gap, 'substitutes, cards, medical breaks not modelled', 'substitutes, medical breaks, handball, dissent and DOGSO/SPA judged from play not modelled')
 WHERE code = 'laws';
COMMIT;
