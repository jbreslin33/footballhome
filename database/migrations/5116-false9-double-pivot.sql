-- 5116: against a double pivot the false 9 takes the BALL-SIDE 6 (owner 11/28: "the issue is firmino is always doing
-- drinkwater but it appears leicester is playing a 442 with 2 cdms"). A plan can now name a man OR men: a JSON list
-- ["their 6", "their 8"] — the engine's matchup takes the nearer one not already taken (DirectOpponents: of his matchup
-- men, the nearer), so it switches as the ball moves. Klopp's false 9: vs 4-4-2 and 4-2-3-1 (both pivots are 6 and 8)
-- the ball-side one; vs a single 6 (4-3-3) still their 6. His press angle hides the nearer of the two.
BEGIN;
UPDATE game_class_vars SET value = '["their 6", "their 8"]', note = 'two holding midfielders: he screens the ball-side one, the far 8 the other'
 WHERE class_id = (SELECT id FROM game_classes WHERE code = 'klopp_false_9') AND var = 'direct_opponent' AND against = '4-2-3-1';
INSERT INTO game_class_vars (class_id, position, var, value, note, against)
SELECT id, '', 'direct_opponent', '["their 6", "their 8"]', 'two holding midfielders: he screens the ball-side one, the far 8 the other', '4-4-2'
  FROM game_classes WHERE code = 'klopp_false_9'
ON CONFLICT (class_id, position, var, against) DO UPDATE SET value = EXCLUDED.value, note = EXCLUDED.note;
UPDATE game_class_methods SET their_numbers = '{6,8}', how = 'hide the pass into their 6 — the nearer one when they play two'
 WHERE class_id = (SELECT id FROM game_classes WHERE code = 'klopp_false_9') AND method = 'angle';

-- game_team_plan: a LIST of men (coach) wins over his marking method; its text is "their 6 or their 8"
DO $$
DECLARE src text;
BEGIN
  src := pg_get_functiondef('game_team_plan'::regproc);
  IF position('coalesce(r.dop ->> ''their'', r.dop #>> ''{}''),' IN src) = 0 THEN RAISE EXCEPTION 'their_man expression not found'; END IF;
  src := replace(src, 'coalesce(r.dop ->> ''their'', r.dop #>> ''{}''),',
    'CASE WHEN jsonb_typeof(r.dop) = ''array'' THEN (SELECT string_agg(x #>> ''{}'', '' or '') FROM jsonb_array_elements(r.dop) x) ELSE coalesce(r.dop ->> ''their'', r.dop #>> ''{}'') END,');
  src := replace(src, '(r.mk IS NOT NULL OR jsonb_typeof(r.dop) = ''string''),', '(r.mk IS NOT NULL OR jsonb_typeof(r.dop) IN (''string'', ''array'')),');
  src := replace(src, 'coalesce(r.mk, CASE WHEN jsonb_typeof(r.dop) = ''string''',
    'CASE WHEN jsonb_typeof(r.dop) = ''array'' THEN (SELECT array_agg(game_their_number(x, p_against))::smallint[] FROM jsonb_array_elements(r.dop) x) ELSE coalesce(r.mk, CASE WHEN jsonb_typeof(r.dop) = ''string''');
  src := replace(src, 'THEN ARRAY[game_their_number(r.dop, p_against)]::smallint[] END),', 'THEN ARRAY[game_their_number(r.dop, p_against)]::smallint[] END) END,');
  EXECUTE src;
END $$;
COMMIT;
