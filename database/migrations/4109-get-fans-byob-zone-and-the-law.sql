-- 📣 Get fans: the BYOB zone on OUR days as a selling point (James 11/30: "yeah i think a sectioned off area on OUR
-- days for byob would be a selling point?"), and the BYOB section rewritten around the actual Pennsylvania text
-- (James: "for byob show me the text from pa law … if you provide the beer you can't charge or you have to provide
-- to those who don't pay. but that in pa anyone can bring beer in to an event?" · "unless the event prohibits").
-- Sources read 11/30: Liquor Code §102 ("Sale"), §491(1), §492(2) (legis.state.pa.us Act 1951-21 PDF); PLCB
-- "Conducting Special Events Where Alcoholic Beverages Will Be Made Available to Attendees" (updated 02/25/2020);
-- 18 Pa.C.S. §7327, §7328 (incl. the exclusion of organizations in §6 of the Solicitation of Funds for Charitable
-- Purposes Act, Act 1990-202), §6310.1; PA Department of State excluded/exempt charities page (paraphrase of §6;
-- the statute's own §6 text was not obtained).  Not legal advice.

BEGIN;

UPDATE proposal_sections s SET body = $b$We own our field, so on **our days** fans can bring their own beer to **a sectioned-off BYOB zone** with a view of the game. A club on a city field can't offer that. On rodeo days it's Ramiro's event and his rules, so no BYOB zone of ours.
**The BYOB zone (our days only)**
- **Where:** one side of the main pitch with a clear view of the game, near the toilets, away from the youth, the walk-out and the kids' zone. Marked on the Field Planner.
- **Getting in:** 21 and over, ID checked at the zone's entrance, a wristband. Entry to the zone is free.
- **In the zone:** cans and plastic only, no glass; coolers welcome; tables, shade, grills where it's safe; bins and recycling.
- **Hours:** opens with the gates (about two hours before kickoff), closes 30 minutes after the final whistle.
- **One sober club person in charge** every game, who can refuse or remove anyone; nobody visibly drunk let in.
- **We never hand out or sell beer** in the zone (see the law below). Food trucks and our scarves can sell beside it.
- **The pitch:** "Bring your own. Watch from the grass." On every flyer, post and big-game listing.
**What the law says** (read 30 November 2026; not legal advice)
- **Selling needs a licence.** The Liquor Code defines a sale as "any transfer of liquor, alcohol or malt or brewed beverages for a consideration" (§102). Selling without a licence is unlawful (§491(1) liquor, §492(2) beer).
- **If the club gives beer away, it must be truly free.** The PLCB's special-events guidance: "the provision of alcohol cannot be predicated upon the purchase of a meal, an admission ticket, donation, payment of any other fee", and anyone 21+ who isn't visibly drunk "must be able to request and receive" it. A ticket plus our beer counts as selling without a licence.
- **Fans bringing their own is not a sale.** Nothing is transferred by us, and no state law bans adults bringing their own onto private land. The host decides: allow it, limit it to a zone, or prohibit it.
- **The bottle-club law** (18 Pa.C.S. §7328) covers a place "operated for profit or pecuniary gain, which admits patrons upon the payment of a fee" and holds 20 or more, with drinks provided or "brought into or kept at the establishment by the patrons". It is a crime only "where the operation of such establishments has been disapproved by the voters" in a local referendum, and it **excludes** Liquor Code licensees and "any organization as set forth in section 6" of the Solicitation of Funds for Charitable Purposes Act.
- **That exclusion may cover us.** Section 6 lists charities exempt from registration; the Department of State's summary includes religious, school, hospital, veterans' and fire-company groups and **charities with $25,000 or less in contributions a year that pay nobody to fundraise**. If Lighthouse fits, we are outside the bottle-club law altogether. Not yet confirmed: the statute's own wording, and how our money counts (donations vs dues).
- **Late night only:** §7327 bars drinking on unlicensed premises after an entry fee only "between the hours of 2 a.m. and 8 a.m.".
- **Minors are the real risk:** knowingly selling or furnishing alcohol to anyone under 21 is a misdemeanour (§6310.1), minimum fine $1,000. Hence the zone, the ID check and the wristbands.
**A gate and the BYOB zone on the same day** now looks low-risk: we sell no beer, the bottle-club law needs a local "no" vote, we are a nonprofit, and we may be excluded by name. Still get it in writing first:
|Option|Risk
|**Free entry and the BYOB zone**|Lowest
|Free entry, paid extras (membership, scarf, reserved seats)|Low
|**A gate and the BYOB zone**|Low on the law as read; confirm in writing before the first one
**Getting it in writing, in December:**
- **The PLCB:** an advisory opinion on our exact facts: our own private land, a nonprofit youth club, fans bring their own to a zone, nothing alcoholic sold or given, a gate of $X, 100 to 500 people, and whether we are a Section 6 organization under §7328.
- **The city:** whether Philadelphia ever voted to disapprove bottle clubs, and any permit or zoning rule for the zone.
- **Our insurance agent:** liquor liability with the zone.
- **Each league's rules** on alcohol at the venue.$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB on our own land';

UPDATE proposal_sections s SET heading = 'BYOB zone on our days' FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB on our own land';

UPDATE proposal_sections s SET body = replace(s.body,
'|**Tailgate**|BYOB on our own land, grills, food trucks, the lot open two hours before|$|In plan (BYOB, with the legal checks)',
'|**The BYOB zone**|Our days only: a sectioned-off area with a view of the game, 21+ wristbands, grills and food trucks beside it, open two hours before. "Bring your own. Watch from the grass."|$|In plan (BYOB zone)')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'All the ideas';

UPDATE proposal_sections s SET body = replace(replace(s.body,
'**BYOB:** yes, on our own land. Entry stays free for everyone; membership buys perks (a scarf, a members'' section, a vote), never entry, until the PLCB answers in writing.',
'**BYOB:** a sectioned-off BYOB zone on our days (see BYOB zone on our days). Membership buys perks (a scarf, a members'' section, a vote); a gate alongside the zone once the PLCB confirms in writing.'),
'see BYOB on our own land', 'see BYOB zone on our days')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans';

UPDATE proposal_sections s SET body = replace(s.body,
'- **The rest of the event:** the supporters'' march, the walk-out with the youth, kids'' zone, food trucks, the tailgate, Autograph Alley.',
'- **The rest of the event:** the BYOB zone, the supporters'' march, the walk-out with the youth, kids'' zone, food trucks, Autograph Alley.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading LIKE 'Option 3:%';

UPDATE proposal_sections s SET body = replace(s.body,
'- **BYOB:** yes at home games, with the house rules?',
'- **BYOB zone:** where it goes, and yes on every one of our days?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE person_todos t SET body = 'Send the PLCB an advisory-opinion request: fans bring their own to a BYOB zone on our days, with and without a gate (own land, nonprofit, nothing sold or given, 100–500 people) — and are we a Section 6 organization under 18 Pa.C.S. §7328?'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Send the PLCB%';
UPDATE person_todos t SET body = 'Ask the city (L&I / zoning): did Philadelphia ever vote to disapprove bottle clubs, and does a BYOB zone on our days need any permit, with and without a gate?'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Ask the city (L&I / zoning)%';
UPDATE person_todos t SET body = 'Write the BYOB zone rules from the December answers (21+ wristbands, cans only, hours, the sober person in charge)'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Write the BYOB house rules%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, 'Mark the BYOB zone on the Field Planner: view of the pitch, near the toilets, away from the youth, the walk-out and the kids'' zone',
       (DATE '2027-02-01' + TIME '09:00') AT TIME ZONE 'America/New_York', DATE '2027-02-28', p.todo_category_id, 1, '#projects/get-fans'
  FROM proposals p WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;

COMMIT;
