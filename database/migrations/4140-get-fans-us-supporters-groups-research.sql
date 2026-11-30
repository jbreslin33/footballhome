-- 📣 Get fans: how US supporters' groups do membership, dues and governance (James 11/30: "also in the project for
-- fans we need the supporters group section right? also info on typical supporters group memberships in usa and
-- dues etc" · "and governance").  Read 30 Nov 2026 (figures are theirs; gaps marked):
--   Sons of Ben: sonsofben.com/faq, sonsofben.com/leadership, 2026 Givebutter membership page; Philly Soccer Page
--     2014-09-29 (first open board election, 12-member board).
--   American Outlaws: theamericanoutlaws.com/membership; $30/yr from a co-branded signup page (may not be the
--     standard rate).
--   Emerald City Supporters: weareecs.com 2026 membership ($25–$50); soundersfc.com membership ($19.74/match
--     supporters' section seats, sold by the club).
--   107IST / Timbers Army: 107ist.org elections pages (member-elected board, 3-year terms, elections committee,
--     2026 elections).  Dues not found.
--   Northern Guard Supporters: noonelikes.us/about-us (no rolls, no dues).
-- Inserted right after "The supporters' group" section.

BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 15;
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 115;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 15, 'How US supporters'' groups do it: dues, perks, governance', $b$Five groups, from their own pages (read 30 November 2026; the figures are theirs).
|Group|Club|Dues|Members get|How it's run
|**Sons of Ben**|Philadelphia Union (MLS)|A yearly membership (2026 price not found)|A kit: membership scarf and pin (past kits: stickers, patches, flags, a discount coin for local businesses); discounts at their tailgates|A 501(c)(3). A Board of Elders are its board and officers, unpaid volunteers. The board used to pick its own members; it moved to member elections (first open election in 2014, a 12-member board)
|**American Outlaws**|US national teams|About $30 a year (from one sign-up page)|A T-shirt redesigned every year, a welcome kit, members-only drops|A national group with 200+ local chapters; $5 of each membership stays with the local chapter
|**Emerald City Supporters**|Seattle Sounders (MLS)|$25 to $50 a year, by kit (2026)|T-shirt, summer scarf, membership card (or a shirt without the scarf). Separately, the club sells seats in the supporters' section, about $19.74 a match|Not found
|**Timbers Army (107IST)**|Portland Timbers (MLS)|Not found|Not found|A board elected by the members, three-year terms, an elections committee; elections held in 2026
|**Northern Guard**|Detroit City FC|**None**|Nothing to buy: support the club and you are a member|No membership rolls, no dues
**What it tells us**
- **$25 to $50 a year with a kit** (scarf or shirt) is the usual price. Ours also gets free entry to every big game, which is worth more than that on its own, so it can sit at the top of that range or a little above.
- **Two models:** paid membership with a kit (Sons of Ben, American Outlaws, ECS) or no dues at all (Northern Guard). We do both: the monthly nights open to anyone, the paid membership for the committed core.
- **Elected and unpaid** is the norm: boards or officers chosen by the members, volunteers. Ours: officers elected yearly at a monthly meeting.
- **Structure:** the big groups are their own nonprofits (Sons of Ben is a 501(c)(3)). Ours starts under the club, which sells the membership and gives the group a budget: no separate bank account, no filings. If it grows, it can become its own nonprofit later.
- **Money to the community:** Sons of Ben's memberships pay for local causes, youth soccer among them. Ours goes to the Lighthouse youth program, which is the same idea at home.$b$
FROM proposals p WHERE p.code = 'get-fans';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Supporter membership:** yes, paid and yearly (decided 30 November). Still open: the price, and what is in the kit?',
'- **Supporter membership:** yes, paid and yearly (decided 30 November). Still open: the price (US groups charge $25 to $50 a year with a kit; ours adds big-game entry), and what is in the kit?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

COMMIT;
