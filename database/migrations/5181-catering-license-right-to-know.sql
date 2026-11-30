-- 5181 — 🥂 Catering club license: a Right-to-Know request to the PLCB for past Philadelphia club license sales
-- (owner 11/30: "do we have examples of last x amount of club lic c or cc gotten in philadelhia and amounts paid" ·
-- "should be public record right?" · "add the right to know request to the project").
-- Research read 2026-11-30: PLCB "Retail Licenses in Effect as of Dec 31, 2022" — Philadelphia 1,448 R + 118 E
-- (quota ≈ 509 at 1 per 3,000 on 1,526,006), 133 club licenses; no published Philadelphia C/CC sale price found;
-- only club-license prices found are Pittsburgh (PAC Club 2014: $18,000 loan to buy a CC, an earlier $35,000 deal
-- fell through — Commonwealth Court 2018); Philly R licenses $140k–$200k+.  PLCB: licenses don't move between
-- counties as a rule (quota-system page).  VE (Warminster, Bucks), Phoenix (Feasterville, Bucks), Tryzub (North
-- Wales, Montgomery) are not in Philadelphia County.  Right-to-Know: 65 P.S. § 67.101 et seq.; agency answers in
-- 5 business days, may extend 30 days.
BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading IN ('Open questions', 'Sources')
   AND NOT EXISTS (SELECT 1 FROM proposal_sections x WHERE x.proposal_id = p.id AND x.heading LIKE 'Right-to-Know request%');
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.sort_order >= 100;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 9, 'Right-to-Know request: what Philadelphia club licenses sold for', $b$**No price for a Philadelphia club license has been published, so we ask the PLCB for the transfer files.** The PLCB is a state agency; under Pennsylvania's Right-to-Know Law its records are public unless an exception applies. The sale itself is private money between two clubs, so whether the price is on file is what the request finds out.
**What we know so far** (read 30 November 2026)
- Philadelphia: 1,448 restaurant + 118 eating-place licenses against a quota of about 509, so no new club licenses. 133 club licenses exist in the county (end of 2022); our seller has to be one of them, since licenses don't move between counties.
- No published Philadelphia club or catering club sale price. The only club prices found are from Pittsburgh: an $18,000 loan to buy a catering club license (2014) and an earlier $35,000 deal that fell through.
- Restaurant licenses in Philadelphia sell for $140,000–$200,000+; a club license should cost far less, since only a qualifying club can use one.
- VE (Warminster, Bucks), Phoenix (Feasterville, Bucks) and Tryzub (North Wales, Montgomery) are outside Philadelphia County: their attorneys are still worth asking, but their licenses can't be bought for here.
**The request** (send to the PLCB's Agency Open Records Officer on the state's standard Right-to-Know form, by email)
> Under the Pennsylvania Right-to-Know Law, I request the following records for club (C) and catering club (CC) liquor licenses for premises in Philadelphia County, for 1 January 2016 to today:
> 1. A list of every transfer application (person-to-person and place-to-place) approved, refused or withdrawn, with the license number, the transferor, the transferee, the premises address and the date of the decision.
> 2. For each approved transfer, the record showing the purchase price or other consideration, as stated in the application or the sales agreement filed with it.
> 3. A list of club and catering club licenses for Philadelphia County that are now in safekeeping, expired, or not renewed, with the license number, the holder and the date.
> 4. Any new club or catering club license issued in Philadelphia County in that period, and the authority it was issued under.
> I prefer electronic copies by email. Please tell me before any fees over $25.
**What happens next**
- The PLCB must answer within 5 business days, or take up to 30 more days if it says so in writing.
- Parts it refuses (for example, prices as confidential business information) can be appealed to the Office of Open Records within 15 business days.
- The safekeeping and non-renewed list is the shopping list: clubs that closed or stopped trading are the likely sellers.
- The public PLCB+ license search already shows each Philadelphia club license's holder, address and status; the request adds the prices and the history.$b$
  FROM proposals p
 WHERE p.code = 'catering-club-license'
   AND NOT EXISTS (SELECT 1 FROM proposal_sections x WHERE x.proposal_id = p.id AND x.heading LIKE 'Right-to-Know request%');

UPDATE proposal_sections s SET body = s.body || E'\n- [PLCB: retail licenses in effect, 31 December 2022](https://web.archive.org/web/2024id_/https://www.lcb.pa.gov/Licensing/Topics-of-Interest/Documents/Retail%20Licenses%20in%20Effect%20as%20of%20December%2031,%202022.pdf)\n- [PLCB: the quota system](https://www.pa.gov/agencies/lcb/licensing/resources-for-licensees/quota-system.html)\n- [PLCB+ license search](https://plcbplus.pa.gov/pub/Default.aspx?PossePresentation=LicenseSearch)\n- [PAC Club of Western PA v. PLCB (2018): $18,000 CC purchase](https://hallapproved.com/pa/cases/appeals/2018/4456728/)\n- [Philadelphia Magazine 2023: Philly license prices and quota](https://www.phillymag.com/restaurants/2023/07/08/neighborhood-bar-liquor-license/)\n- [PA Office of Open Records: how to file a Right-to-Know request](https://www.openrecords.pa.gov/RTKL/HowToFile.cfm)'
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Sources'
   AND s.body NOT LIKE '%Right-to-Know request%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body, NULL, v.due, c.id, 1, '#projects/catering-club-license'
  FROM (SELECT id FROM todo_categories WHERE name = 'Catering club license' ORDER BY id DESC LIMIT 1) c,
(VALUES
 ('Right-to-Know: send the PLCB request for Philadelphia club / catering club transfers since 2016 (prices, safekeeping list)', DATE '2026-12-11'),
 ('Right-to-Know: PLCB answer due (5 business days, or the date of its 30-day extension); appeal refused parts to Open Records within 15 business days', DATE '2026-12-18')
) AS v(body, due)
 WHERE NOT EXISTS (SELECT 1 FROM person_todos t WHERE t.category_id = c.id AND t.body LIKE 'Right-to-Know: send%');

COMMIT;
