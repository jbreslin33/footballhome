-- 5373: ⚖️ Laws tab shows each Law's status, its measures (game_law_measures, mig 5370) and its judgements — the labels.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'taxonomy', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Taxonomy — law: wired',            'law_status_wired',    'in the engine', 1026),
    ('Taxonomy — law: partial',          'law_status_partial',  'partly in the engine', 1027),
    ('Taxonomy — law: teaching',         'law_status_teaching', 'listed only', 1028),
    ('Taxonomy — law: measures heading', 'law_measures',        'Measures', 1029),
    ('Taxonomy — law: judgements head',  'law_judgements',      'Judgements', 1030),
    ('Taxonomy — law: engine reads it',  'law_in_engine',       'engine reads it', 1031),
    ('Taxonomy — law: dictionary only',  'law_dictionary',      'not in the engine', 1032),
    ('Taxonomy — law: allowed range',    'law_range',           'Law allows', 1033),
    ('Taxonomy — law: made by world',    'law_by_world',        'the engine decides it exactly', 1034),
    ('Taxonomy — law: made by referee',  'law_by_referee',      'the referee', 1035),
    ('Taxonomy — law: made by assistant','law_by_assistant',    'an assistant referee', 1036)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'taxonomy' AND m.tier = v.tier);
COMMIT;
