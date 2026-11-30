-- 🥂 Catering club license becomes a project on #projects (James 11/30: "we need a plan to get a club catering
-- license" · "in pa" · "we are in philadephia" · "we are a non profit" · "lighthouse" · "199 East Erie Avenue" ·
-- "VE club, Ukranians and phoenix and danubia all have this and we don't lol" · "we already use special occassions
-- permits" · "we use those for barn nights" · "lighthouse owns everyting" · "we need this totally laid out with
-- risks etc" · "cc licences should be a project right?").  Same content as the Claude doc "Lighthouse Catering
-- Club Liquor License: Plan & Risks"; every step is a to-do under ✅ 🥂 Catering club license linked to
-- #projects/catering-club-license.
--
-- Law as read 2026-11-30 (not legal advice; the attorney confirms in phase 1):
--   SOP eligibility: any 501(c)(3)/(c)(6) since Act 56 of 2025 (PLCB eligible-entities list); 9 days + one run of
--     10 consecutive days a calendar year; first-time 30 days ahead, after that 10 business days.
--   40 Pa. Code § 5.83 catering = non-member groups using the club's facilities by arrangement ≥ 24 h ahead,
--     paid by the non-members, records kept; § 5.86 C → CC exchange for a full license year, only where the
--     municipality has approved such licenses, fee = renewal filing fee + a restaurant-license fee.
--   § 5.72 membership records, § 5.81 club follows its bylaws, § 5.82 food concession, § 3.21 distance rule,
--     § 5.321 minors exception excludes clubs, § 17.13 protests within 30 days of posting.
--   NOT verified: the club definition text (47 P.S. § 1-102), quota exemption, dollar fees, posting days.
-- Calendar 2026: 9 Barn Nights (Apr 10 … Dec 18), 23 barn rental days.

BEGIN;

INSERT INTO todo_categories (name, icon, sort_order)
SELECT 'Catering club license', '🥂', 12
 WHERE NOT EXISTS (SELECT 1 FROM todo_categories WHERE name = 'Catering club license');

INSERT INTO proposals (code, icon, title, summary, status_code, as_of, kind, sort_order, todo_category_id)
SELECT 'catering-club-license', '🥂', 'Catering club liquor license for the Barn',
       'From James Breslin: get a Pennsylvania club liquor license (C) for the Barn at 199 East Erie Avenue, then exchange it for a catering club license (CC), the license VE, the Ukrainians, Phoenix and Danubia hold. Special Occasion Permits cap us at 9 days a year (2026 used all 9 on Barn Nights) and the 23 barn rentals had no club bar. Six phases, three gates, every step a to-do under 🥂 Catering club license.',
       'in_progress', DATE '2026-11-30', 'project', 20,
       (SELECT id FROM todo_categories WHERE name = 'Catering club license' ORDER BY id DESC LIMIT 1)
 WHERE NOT EXISTS (SELECT 1 FROM proposals WHERE code = 'catering-club-license');

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, v.sort_order, v.heading, v.body FROM proposals p,
(VALUES
 (1, 'Summary', $b$From James Breslin.
**Lighthouse should apply for a club liquor license (C) for the Barn at 199 East Erie Avenue, then exchange it for a catering club license (CC).** That is the license VE, the Ukrainians, Phoenix and Danubia hold. It lets the club sell drinks at Barn Nights and at hall rentals without a permit each time.
- **Why now:** Special Occasion Permits allow 9 days a year plus one run of 10 consecutive days. Lighthouse held 9 Barn Nights in 2026, so the cap is already reached. Monthly Barn Nights in 2027 would be 12.
- **Money left on the table:** 23 barn rental days in 2026 with no club bar.
- **Biggest advantage:** Lighthouse owns the property, so the club controls its premises.
- **Biggest open question:** whether Lighthouse itself fits the Liquor Code's definition of a "club" (members admitted by application and vote, dues, elected officers), or whether a member club entity should hold the license. The attorney settles this first.
- **Decision needed:** board approval to retain a liquor attorney and start phase 1.$b$),
 (2, 'The plan', $b$Six phases, three gates. Estimated timing; the attorney's first review sets the real dates. Nothing is spent past phase 1 until the attorney clears the first gate. Each line is a to-do under 🥂 Catering club license.
|Phase|What|When
|**1. Decide and scope**|Board approves; retain a liquor attorney; the peer clubs' bylaws and attorney names; the Barn's zoning, Certificate of Occupancy and food license status; insurance quotes|Dec 2026 – Jan 2027
|**Gate 1**|Attorney clears the club structure, the quota question and the distance rule|Jan 2027
|**2. Club structure**|Bylaws: membership by application and vote, dues, elected officers, regular meetings, membership records. Or a member club entity that leases the Barn from Lighthouse|Jan – Mar 2027
|**3. City approvals** (alongside 2)|Zoning and Certificate of Occupancy for club use; food license fixed; nonprofit registration with Revenue; city taxes current|Jan – Jun 2027
|**Gate 2**|Club structure and city paperwork in place|Mar – Jun 2027
|**4. Club license (C)**|Meet the near neighbours and the councilmember first; file in PLCB+ with floor plan, deed and bylaws; notice posted at the Barn; 30-day protest window; enforcement inspection|Apply about Apr 2027; months to issue
|**Gate 3**|Club license issued|Late 2027 (estimate)
|**5. Open the bar**|RAMP training, liquor liability insurance, a bar manager, PA-sourced stock, a written minors policy. Barn Nights move off Special Occasion Permits|On issue
|**6. Catering club license (CC)**|Surrender the C, receive the CC; bar at Barn rentals booked 24+ hours ahead, paid by the renters; catering log; 990-T reporting|Next license-year renewal
Until phase 5, keep using Special Occasion Permits for Barn Nights and save the 10-day run for a summer stretch.$b$),
 (3, 'The licenses compared', $b$The catering club license is the one that pays: it adds sales to non-member groups renting the Barn on top of what a club license allows.
|Option|Who can hold it|What it allows|Limits
|**Special Occasion Permit**|Any 501(c)(3) or 501(c)(6) since Act 56 of 2025|Sell alcohol at fundraisers for the organization itself|9 days + one 10-day run a year; apply 30 days ahead the first time, 10 business days after
|**Club license (C)**|A nonprofit club that owns or leases its quarters|Sell to members and their guests at the clubhouse|Members and guests only (to confirm); food sold or a food concession
|**Catering club license (CC)**|A club license holder, by exchange for a full license year|Club privileges plus non-member groups using the club's facilities by arrangement made 24+ hours ahead, paid by the non-members|Catering records; a health license; the municipality must have approved such licenses
|**Off-premises catering permit**|Hotel, restaurant, eating place and brewery pub licensees only|Cater at another site|Not open to clubs$b$),
 (4, 'Requirements', $b$Ownership is done; the club structure and the city approvals are the real work. "(confirm)" = from general knowledge of the Liquor Code, the attorney verifies.
**Club structure**
- A nonprofit club with a constitution and bylaws it follows (40 Pa. Code § 5.81)
- Members admitted by written application and a vote (confirm)
- Membership record: date of application, date of admission after election (§ 5.72)
- Dues collected, officers elected, regular meetings (confirm)
- In existence at least one year (confirm): Lighthouse dates to the 1890s
- Occupies its quarters as owner or lessee: Lighthouse owns 199 East Erie Avenue
**City of Philadelphia**
- Zoning and Certificate of Occupancy for club or assembly use of the Barn (confirm)
- Food establishment license (Public Health, then L&I); a catering club needs a valid health license
- Commercial Activity License, or nonprofit registration with the Revenue Department
- City taxes current
**State (PLCB)**
- Application in PLCB+ with floor plan, deed, bylaws, officers
- Notice posted at the premises; protests within 30 days of posting (§ 17.13)
- Enforcement inspection (confirm)
- Catering records once a CC: when arranged, by whom, about how many people (§ 5.83)
**Operations**
- RAMP training for servers and managers
- Liquor liability insurance
- Alcohol only from PA sources: state stores for wine and spirits, a distributor for beer (confirm)
- 990-T reporting for sales to non-members (confirm with the accountant)$b$),
 (5, 'Risks', $b$The two risks that could stop the license are the club definition and kids on the premises. Both are settled by how the license is set up before applying.
|Risk|Likelihood|Impact|What we do
|Lighthouse does not fit the "club" definition (it serves the public, not members admitted by vote)|Medium|Stops the application|Attorney decides first: amend bylaws for a voting membership, or a member club entity leases the Barn
|**Minors on licensed premises.** A youth club, and the minors exception for family restaurants does not cover clubs (§ 5.321)|High|Violations, fines, license at risk|License only the Barn; no youth programming in the Barn during bar hours; written policy; ID checks
|Distance rule: the Board may refuse a club license near a school, church or public playground (§ 3.21)|Medium|Refusal or a hearing|Attorney measures early; Lighthouse owns and runs the playground and fields
|Neighbour, police or City protest within 30 days of posting|Medium|Hearing, months of delay, conditions|Meet the neighbours and the district councilmember before posting; good-neighbour rules on hours, noise, parking
|Zoning or Certificate of Occupancy does not allow club use with alcohol|Medium|Months of delay, zoning board|Pull zoning and CO in phase 1; file any variance early
|Food license gap (the Sep 10 "Barn permanent food vending issue")|Medium|Blocks the CC|Fix the food license first; a food concession is allowed (§ 5.82)
|Philadelphia has not approved catering club licenses (§ 5.86)|Low|No CC|Attorney confirms before money is spent on the C
|Enforcement: minors, after-hours, non-members outside catered events|Medium once open|Fines, suspension, loss of license|RAMP for every server, a bar manager, written procedures, catering log
|Tax: bar profit is unrelated business income|Low – medium|Tax bills|Accountant sets up 990-T; the bar supports the mission
|Insurance cost or refusal (liquor liability at a youth club)|Medium|Could erase the profit|Quotes in phase 1
|Volunteers running a licensed bar to the rules|Medium|Violations, burnout|A named bar manager; paid bar staff for rentals$b$),
 (6, 'Costs', $b$No dollar figure for the club or catering club license is verified yet. The attorney's quote and the PLCB fee schedule fill this in during phase 1.
|Item|When|Amount
|Liquor attorney|One-time|Quotes (ask the peer clubs who they used)
|Club license (C) fees|One-time + yearly|To confirm with PLCB
|Catering club exchange|At a renewal|Renewal filing fee + a fee equal to a restaurant license (§ 5.86); amount to confirm
|Philadelphia food license|Yearly|To confirm (a caterer license is $275)
|Zoning or Certificate of Occupancy changes|One-time|Depends on L&I
|Liquor liability insurance|Yearly|Quotes
|RAMP training|Every 2 years per server|To confirm
|Bar fit-out: coolers, taps, point of sale, storage|One-time|Estimate after a walkthrough$b$),
 (7, 'Open questions', $b$- Does Lighthouse itself qualify as a "club", or should a member club entity hold the license and lease the Barn?
- Are club licenses outside the Philadelphia County quota, so no license is bought at auction?
- Club license fees and the catering club exchange fee in Philadelphia
- Does the distance rule apply, with Lighthouse owning the nearby fields and playground?
- Does Philadelphia allow catering club licenses?
- What the Barn's zoning and Certificate of Occupancy allow today
- The Sep 10 food vending issue: status, and which food license the Barn holds
- Which attorney VE, the Ukrainians, Phoenix and Danubia used, and their bylaws
**Contacts:** PLCB Bureau of Licensing 717-783-8250, ra-lblicensing@pa.gov · PLCB Office of Chief Counsel ra-lblegal@pa.gov · Philadelphia Office of Food Protection 215-685-7494$b$),
 (8, 'Sources', $b$- [PLCB: Special Occasion Permits](https://www.pa.gov/agencies/lcb/licensing/resources-for-licensees/special-occasion-permits)
- [PLCB: SOP eligible entities list (Act 56 of 2025)](https://www.pa.gov/content/dam/copapwp-pagov/en/lcb/documents/licensing/resources-for-licensees/documents/special_occasion_permit_eligible_entities.pdf)
- [PLCB: Summary of Act 56 of 2025](https://www.pa.gov/content/dam/copapwp-pagov/en/lcb/documents/legal/documents/summary_act_56_of_2025.pdf)
- [40 Pa. Code § 5.72: club membership records](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-5-72)
- [40 Pa. Code § 5.81: club follows its bylaws](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-5-81)
- [40 Pa. Code § 5.82: food concessions](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-5-82)
- [40 Pa. Code § 5.83: catering by clubs](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-5-83)
- [40 Pa. Code § 5.86: exchange of club and catering club licenses](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-5-86)
- [40 Pa. Code § 3.21: distance rule](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-3-21)
- [40 Pa. Code § 5.321: minors exception (not clubs)](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-5-321)
- [40 Pa. Code § 17.13: protests within 30 days](https://www.law.cornell.edu/regulations/pennsylvania/40-Pa-Code-SS-17-13)
- [PSP Liquor Control Enforcement: club and catering club guidelines](https://www.pa.gov/agencies/psp/contact-psp/bureau-and-office-directory/liquor-control-enforcement/guidelines.html)
- [Philadelphia: food caterer license](https://www.phila.gov/services/permits-violations-licenses/get-a-license/business-licenses/food-businesses/get-a-food-caterer-license/)
- [Philadelphia: food or drinks at a special event](https://www.phila.gov/services/permits-violations-licenses/apply-for-a-permit/apply-to-provide-food-or-drinks-at-a-special-event/)$b$)
) AS v(sort_order, heading, body)
WHERE p.code = 'catering-club-license'
  AND NOT EXISTS (SELECT 1 FROM proposal_sections s WHERE s.proposal_id = p.id);

-- The to-dos: James's (person 1), one box in the band, each shown from the start of its month (9 AM club time).
INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body,
       CASE WHEN v.starts IS NULL THEN NULL ELSE (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York' END,
       v.due, c.id, 1, '#projects/catering-club-license'
FROM (SELECT id FROM todo_categories WHERE name = 'Catering club license' ORDER BY id DESC LIMIT 1) c,
(VALUES
 ('Board: approve going for a club liquor license (C → catering club) and retaining a liquor attorney', NULL::date, DATE '2026-12-15'),
 ('Ask VE, the Ukrainians, Phoenix and Danubia which liquor attorney they used; get their bylaws', NULL, DATE '2026-12-15'),
 ('Retain a liquor attorney; send them this project', NULL, DATE '2026-12-31'),
 ('Pull the Barn''s zoning and Certificate of Occupancy (L&I)', NULL, DATE '2026-12-31'),
 ('Find out the Sep 10 Barn food vending issue: status and which food license the Barn holds', NULL, DATE '2026-12-31'),
 ('Liquor liability insurance quotes for the Barn', DATE '2027-01-04', DATE '2027-01-15'),
 ('Gate 1: attorney confirms club structure (Lighthouse or a member club), quota, distance rule, CC allowed in Philadelphia', DATE '2027-01-04', DATE '2027-01-31'),
 ('Bylaws amended: membership by application and vote, dues, officers, regular meetings; membership records started', DATE '2027-02-01', DATE '2027-03-31'),
 ('City: zoning / Certificate of Occupancy for club use of the Barn; file any variance', DATE '2027-02-01', DATE '2027-04-30'),
 ('City: food license for the Barn fixed; nonprofit registration with Revenue; city taxes current', DATE '2027-02-01', DATE '2027-04-30'),
 ('Meet the near neighbours and the district councilmember before posting', DATE '2027-03-01', DATE '2027-03-31'),
 ('File the club license (C) application in PLCB+ (floor plan, deed, bylaws, officers)', DATE '2027-04-01', DATE '2027-04-30'),
 ('Phase 5 ready: RAMP training, bar manager, minors policy, PA-sourced stock', DATE '2027-06-01', DATE '2027-09-30')
) AS v(body, starts, due);

COMMIT;
