-- 5082: matchup → directOpponent (owner 11/28: "why not just have Klopp over ride the generic directOpponent lol").
-- ONE variable: each generic plan says once, for the whole team, that a man's direct opponent is whoever stands
-- opposite him on their board; an interpretation overrides a slot (Klopp's 9 → their 6, he drops off the CB).
BEGIN;
DELETE FROM game_class_vars v USING game_classes c
 WHERE c.id = v.class_id AND c.code = 'g433' AND v.position = 'ST' AND v.var = 'matchup';
UPDATE game_class_vars SET var = 'direct_opponent', note = 'he drops off their CB and screens their 6'
 WHERE var = 'matchup';
INSERT INTO game_class_vars (class_id, position, var, value, note)
SELECT id, '', 'direct_opponent', '{"expr":"whoever stands opposite him on their board"}', 'set when we see their formation'
  FROM game_classes WHERE code IN ('g433', 'g442', 'g4231');
UPDATE game_class_member_types SET name = 'direct_opponent', type = 'TheirSlot',
       doc = 'the opponent position he is responsible for out of possession'
 WHERE kind = 'var' AND name = 'matchup';
COMMIT;
