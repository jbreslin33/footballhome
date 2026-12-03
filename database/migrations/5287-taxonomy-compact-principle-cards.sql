-- 5287: 📜 Compact principle cards + full-page principle sheet (owner 12/03: "the cards are too big. they should be
-- compact. number, name, x sources. x concepts linked" · "toss in overlap? and schools?" · "i am confused on the engine
-- behaviours. like is that concepts implemented in engine?" · "when you click a principle a full page detailed popup").
-- Card line: '1. Penetration · 22 sources · 20 overlap · 14 schools · 34 concepts'. The sheet says how many of the linked
-- concepts the engine has built (status wired) instead of the count of tagged code spots.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Football', v.label, 'taxonomy', v.tier, v.body, v.so, true, false
  FROM (VALUES
    ('Taxonomy — principle card: sources that overlap it',     'pr_overlaps_n',     '· {n} overlap',  928),
    ('Taxonomy — principle card: schools',                     'pr_schools_n',      '· {n} schools',  929),
    ('Taxonomy — principle card: concepts linked',             'pr_concepts_n',     '· {n} concepts', 930),
    ('Taxonomy — principle sheet: concepts linked and built',  'pr_concepts_built', '{c} concepts linked · {w} built in the engine · {q} not built yet', 931),
    ('Taxonomy — principle sheet: concept built in the engine','pr_tag_built',      'built in the engine', 932),
    ('Taxonomy — principle sheet: concept not built yet',      'pr_tag_not_built',  'not built yet', 933)
  ) AS v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'taxonomy' AND m.tier = v.tier);
