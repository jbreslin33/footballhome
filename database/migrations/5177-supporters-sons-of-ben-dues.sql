-- 5177 — 🥁 Supporters' group: Sons of Ben's dues, past and present (owner 11/30: "find old price for sons of
-- ben" · "add it").  Sources, read 30 Nov 2026: sonsofben.bigcartel.com/product/2025-sons-of-ben-membership
-- (2025: $30 returning / $35 new); sonsofben.com/blog/2013/08/2014-and-beyond ($40 → $27 for 2014, after a
-- River End season-ticket revenue deal with the Union); sonsofben.com/blog/2016/12/the-nack-12716 and
-- /2017/3/the-nack-3117 ($30 renew / $35 new).  2026 price still not published (Givebutter page lists the kit only).
BEGIN;
UPDATE proposal_sections s
   SET body = replace(s.body,
       '|A yearly membership (2026 price not found)|',
       '|**$30 a year renewing, $35 new** (2025). Earlier: $40 (2013), cut to $27 for 2014 after a River End season-ticket deal with the Union, $30 / $35 again by 2016–17. 2026 price not published|')
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'supporters'
   AND s.heading = 'How US supporters'' groups do it: dues, perks, governance';
COMMIT;
