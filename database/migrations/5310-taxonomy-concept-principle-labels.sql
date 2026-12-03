-- 5310: 🔗 Labels for the concept ↔ principle links (mig 5309) on #football-taxonomy: a principle sheet lists the
-- concepts that are ways of doing it and those that help with it; a concept sheet lists its principles.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'taxonomy', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Taxonomy — principle sheet: concepts that are ways of doing it', 'pr_impl_way_of',   'Ways of doing it (concepts)', 922),
    ('Taxonomy — principle sheet: concepts that help with it',         'pr_impl_supports', 'Helps with it (concepts)',    923),
    ('Taxonomy — principle sheet: no concept linked',                  'pr_impl_none',     'No concept linked yet — the card keeps its place.', 924),
    ('Taxonomy — concept sheet: its principles',                       'f_play_principles', 'Principles',                 925),
    ('Taxonomy — concept sheet: principle it is a way of',             'f_pp_way_of',      'way of',                      926),
    ('Taxonomy — concept sheet: principle it helps with',              'f_pp_supports',    'helps',                       927)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'taxonomy' AND m.tier = v.tier);
