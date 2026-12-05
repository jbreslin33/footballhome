-- 5378: ⚖️ Law 7 — The Duration of the Match (logical order, no shortcuts: Laws 1-4 done, 7 next on the 🗺 Map).
-- core::MatchDuration (game/src/core/MatchDuration.hpp) reads half_minutes ("law.7.<code>"); the daemon and the concept
-- clips build the half from it (GAME_HALF_MINUTES left only as halves agreed shorter before the start, 7.1). The added
-- time (7.3) was already the World's (G5.146, §8.250: the referee's stoppages, rounded up to whole minutes as the half's
-- own time runs out). NEW: 7.4 — a penalty awarded or kicked as time runs out extends the half until it is completed
-- (before, the half-time whistle wiped it). The interval, drinks/cooling breaks, extra time and abandonment are listed,
-- not in the engine: the second half kicks off at once.
-- Checked 12/05 against https://www.theifab.com/laws/latest/the-duration-of-the-match/ (Law 7.1-7.5).
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (7, 7, 'law-7-duration-of-the-match', 'The Duration of the Match',
        'Two equal halves of 45 minutes (shorter only if agreed before the start and the competition allows); a half-time interval of at most 15 minutes; the referee adds the time lost in each half (substitutions, injuries, time-wasting, sanctions, drinks and cooling breaks, VAR, goal celebrations, any other delay); a half is extended until a penalty kick is completed; an abandoned match is replayed unless the competition says otherwise.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (7, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 7 The Duration of the Match (7.1-7.5), https://www.theifab.com/laws/latest/the-duration-of-the-match/ — read 12/05', true);

INSERT INTO game_law_measures (law_id, code, title, what, value, unit, law_min, law_max, in_engine, sort_order) VALUES
 (7, 'half_minutes', 'Each half', 'Two equal halves of 45 minutes; shorter only if the referee and both teams agree before the start and the competition allows.', 45, 'min', NULL, 45, true, 1),
 (7, 'halves', 'Halves', 'Two equal halves. The engine''s match is built of two (World period 1 and 2) and does not read this.', 2, 'halves', NULL, NULL, false, 2),
 (7, 'interval_max_min', 'Half-time interval', 'Players are entitled to an interval of at most 15 minutes; the competition states it, only the referee changes it. We play none: the second half kicks off at once.', NULL, 'min', NULL, 15, false, 3),
 (7, 'drinks_break_max_min', 'Drinks break', 'A medical stoppage the competition may allow, at most one minute; its time is added. Not modelled.', NULL, 'min', NULL, 1, false, 4),
 (7, 'cooling_break_min', 'Cooling break', 'A medical stoppage the competition may allow, 90 seconds to 3 minutes; its time is added. Not modelled.', NULL, 'min', 1.5, 3, false, 5),
 (7, 'extra_time_drinks_max_min', 'Drinks at the extra-time interval', 'A short drinks break of at most one minute at the interval in extra time. No extra time in the engine.', NULL, 'min', NULL, 1, false, 6);

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (37, 7, 'two-halves', 'Two equal halves of 45 minutes', 'Kick-off → 45 minutes and the time added → half-time; the other side kicks off → 45 more and the time added → full time.', 'referee', 'wired', 1),
 (38, 7, 'added-time', 'Allowance for time lost', 'Time lost in the half (the referee''s stoppages: injuries, the other stoppages the restarts don''t name) → shown in whole minutes as the half''s own time runs out. Substitutions, sanctions, VAR and medical breaks are not in the engine; goal celebrations and time-wasting sit inside the share fitted to DFL''s 95.5-minute match.', 'referee', 'wired', 2),
 (39, 7, 'added-time-not-reduced', 'Added time may grow, never shrink', 'The minimum shown → the referee may add to it for time lost in the added time, never take from it. Ours never adds to it.', 'referee', 'teaching', 3),
 (40, 7, 'no-second-half-correction', 'No making up in the other half', 'A timekeeping slip in the first half → not corrected by changing the second half''s length. The second half starts at 45:00 whatever was added.', 'referee', 'wired', 4),
 (41, 7, 'penalty-extends-half', 'Half extended for a penalty', 'A penalty to be taken or retaken as time runs out → the half goes on until it is completed (the ball stops, goes out or in, or anyone else plays it).', 'referee', 'wired', 5),
 (42, 7, 'half-time-interval', 'Half-time interval', 'Half-time → players may rest up to 15 minutes, as the competition states. Not modelled: the second half kicks off at once.', 'referee', 'teaching', 6),
 (43, 7, 'medical-breaks', 'Drinks and cooling breaks', 'The competition allows them → drinks at most 1 minute, cooling 90 s to 3 minutes, the time added to the half.', 'referee', 'teaching', 7),
 (44, 7, 'abandoned-match', 'Abandoned match', 'Abandoned → replayed unless the competition decides otherwise; a side that caused it by falling below seven players generally loses the match.', 'referee', 'teaching', 8);

UPDATE game_taxonomy_categories
   SET holds = 'game_ref_laws (the referee''s Laws) · game_law_measures (every number a Law sets; core::Pitch reads Law 1, core::MatchBall Law 2, core::TeamSize Law 3, core::MatchDuration Law 7) · physics settings',
       gap = 'Laws 8, 10 not listed; zones and physics not rows; lines zero-width; ball pressure, substitutes, cards, half-time interval, medical breaks not modelled; 12 of the 2015/16 keeper kits not found (Villa none); restart distances (Laws 8, 13-17) still in tactic_restarts'
 WHERE code = 'laws';
COMMIT;
