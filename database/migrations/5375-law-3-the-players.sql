-- 5375: ⚖️ Law 3 — The Players (owner 12/04 "yes go"; logical order, no shortcuts). Third Law of layer 1 on the 🗺 Map.
-- core::TeamSize (game/src/core/TeamSize.hpp) reads players_max / players_min ("law.3.<code>"); the match loader
-- (server::loadMatchFromDb) refuses a match whose side is outside 7-11 or has not exactly one goalkeeper, and the daemon
-- does not start (drills and sandboxes are not matches and do not ask). All 27 formations: 11 places, one GK.
-- Substitutions, changing the goalkeeper, sent-off players, extra persons and the captain are listed, not in the engine:
-- nobody leaves the field and there are no cards yet. value NULL = a range or a competition's choice we do not model.
-- Checked 12/04 against https://www.theifab.com/laws/latest/the-players/ (Law 3.1-3.10).
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (3, 3, 'law-3-the-players', 'The Players',
        'Two teams of at most eleven, one of them the goalkeeper; no match with fewer than seven. Substitutes (up to five in official competitions, three opportunities plus half-time; three to fifteen named), changing the goalkeeper, sent-off players, extra persons on the field and the captain.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (3, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 3 The Players (3.1-3.10), https://www.theifab.com/laws/latest/the-players/ — read 12/04', true);

INSERT INTO game_law_measures (law_id, code, title, what, value, unit, law_min, law_max, in_engine, sort_order) VALUES
 (3, 'players_max', 'Players a side', 'At most eleven, one of whom must be the goalkeeper.', 11, 'players', NULL, 11, true, 1),
 (3, 'players_min', 'Fewest a side', 'A match may not start or continue if either team has fewer than seven.', 7, 'players', 7, NULL, true, 2),
 (3, 'subs_used_max', 'Substitutes used', 'Official competitions: up to five (other matches six, or more if agreed). We play with none: nobody leaves the field yet.', NULL, 'players', NULL, 5, false, 3),
 (3, 'sub_opportunities', 'Substitution opportunities', 'Official competitions: three, plus half-time; one stoppage counts once.', NULL, 'stoppages', NULL, 3, false, 4),
 (3, 'subs_named', 'Substitutes named', 'Competition rules set it: from three to fifteen.', NULL, 'players', 3, 15, false, 5),
 (3, 'sub_leave_s', 'Leaving for a substitute', 'The replaced player leaves within ten seconds of the board, at the nearest point.', 10, 's', NULL, 10, false, 6);

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (21, 3, 'team-size', 'Eleven a side, seven at least', 'A side of more than eleven or fewer than seven → no match (the daemon does not start it).', 'world', 'wired', 1),
 (22, 3, 'one-goalkeeper', 'One goalkeeper', 'Each side names exactly one goalkeeper → else no match (the daemon does not start it).', 'world', 'wired', 2),
 (23, 3, 'substitution', 'Substitution', 'Referee told, a stoppage, the player off (nearest point, ten seconds), the substitute on at the halfway line on the signal → he is a player.', 'referee', 'teaching', 3),
 (24, 3, 'goalkeeper-change', 'Changing the goalkeeper', 'Referee told, during a stoppage → any player may swap with the goalkeeper; without permission → both cautioned when the ball is next out.', 'referee', 'teaching', 4),
 (25, 3, 'sent-off-replacement', 'Sent off: replaced or not', 'Sent off after the list but before kick-off → a named substitute may replace him; after kick-off → no replacement.', 'referee', 'teaching', 5),
 (26, 3, 'extra-person', 'Extra person on the field', 'Interferes → stop; team official or substitute → direct free kick or penalty, outside agent → dropped ball; removed and reported.', 'referee', 'teaching', 6),
 (27, 3, 'goal-extra-person', 'Goal with an extra person on', 'Extra person of the scoring side interfered → no goal (direct free kick); of the conceding side → goal stands.', 'referee', 'teaching', 7),
 (28, 3, 'captain', 'Team captain', 'Each team has a captain on the field in an armband → no special status, some responsibility for the team''s behaviour.', 'referee', 'teaching', 8);

UPDATE game_taxonomy_categories
   SET holds = 'game_ref_laws (the referee''s Laws) · game_law_measures (every number a Law sets; core::Pitch reads Law 1, core::MatchBall Law 2, core::TeamSize Law 3) · physics settings',
       gap = 'Laws 4, 7, 8, 10 not listed; zones and physics not rows; lines zero-width; ball pressure, substitutes, cards not modelled; restart distances (Laws 8, 13-17) still in tactic_restarts'
 WHERE code = 'laws';
COMMIT;
