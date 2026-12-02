-- 🥁 The supporters' second proposed ad: "Imagine it." — paint the picture, to compare with the Keepers'
-- neighbourhood ad (James 12/01: "imagine the club you support because of your work is playing in the US Open Cup
-- vs a pro team in the heart of Philadlephia at the historic Lighthosue field. The same field taht manchester
-- united played on in 1952. That pro teams used as their home field." · "it was uhrik truckers" · "we want to
-- evoke emotion?" · "one for lighthouse keepers and one for generic supports that is 'imagnie' and inspiring" ·
-- "build both prposes ads and we can compare").
-- Facts and where they stand: Man United 4-0 Philly All-Stars at Lighthouse Field (Inquirer 1952-05-12); the Uhrik
-- Truckers, ASL champions, at Lighthouse BC Field (1955-04-04) — home per James; five national junior titles
-- 1938/48/49/57/67; Olympians, World Cup players, 7 National Soccer Hall of Famers, a Lighthouse man among the
-- Hall's founders (frontend/exhibit/lighthouse-history.html).  "Original supporters' group" / state Hall of Fame
-- left out until the research lands.
-- Built by scripts/ads/create-ad.js 'supporters-imagine' (PAUSED, Keepers lead form reused → same #leads column).
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, is_active, sort_order, client_side, is_public)
VALUES ('Marketing', 'Meta ad caption — supporters, "Imagine it."', 'meta_ad_caption', 'supporters-imagine',
'Imagine it.

Lighthouse against a pro team in the US Open Cup. Front & Erie, in the heart of Philadelphia. The end behind the goal packed and loud, and you''re one of the reasons it''s there.

It''s happened on this ground before. Manchester United played here in 1952. The Uhrik Truckers, champions of the American Soccer League, made it their home. Lighthouse won five national junior titles, and its players went on to the Olympics and the World Cup. Seven of them are in the National Soccer Hall of Fame, and a Lighthouse man helped found it.

Lighthouse has played since 1893. Now it''s starting a supporters'' group, and what it turns into is up to the people who start it.

Founding members join free. Sign up and we''ll text you when we first meet.',
        true, 2, true, false);
COMMIT;
