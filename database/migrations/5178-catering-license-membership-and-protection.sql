-- 5178 — 🥂 Catering club license: who the members are, and how Lighthouse is protected from them (owner 11/30:
-- "also question for supporter group along with members for teams. so how can this be structured to help for club
-- catering licen[se]" · "we would be basically starting it on the soccer side and our executive director is aware.
-- but how does this turn club wide or does it need to be club wide for cc?" · "yes add it but i need how lh is
-- protected from members lol" · "its been an org since 1893 lol").
--
-- Law as read 2026-11-30, Liquor Code (Act 21 of 1951) § 102 "Club", verbatim: a "reputable group of individuals
-- associated together not for profit"; liquor "only secondary"; incorporated = continuous existence ≥ 1 year
-- (unincorporated 10); occupies quarters as owner or lessee; must "admit members by written application,
-- investigation and ballot", hold regular meetings and conduct business "through officers regularly elected";
-- may collect dues from elected members, keep Board-prescribed records; Board refuses if the charter isn't held by
-- the original incorporators or legitimate successors.  NOT read verbatim (attorney confirms): § 406 members-only
-- sales, § 403 members list with the application, § 461 quota.  The protection measures are a plan for the
-- attorney to draft, not legal advice; how PA nonprofit law treats "members" is the attorney's first question.
BEGIN;

-- Two new sections after Requirements: shift Risks … Sources down two.
UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.sort_order >= 5
   AND NOT EXISTS (SELECT 1 FROM proposal_sections x WHERE x.proposal_id = p.id AND x.heading = 'Protecting Lighthouse from its members');
UPDATE proposal_sections s SET sort_order = s.sort_order - 98
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.sort_order >= 100;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, v.sort_order, v.heading, v.body FROM proposals p,
(VALUES
 (5, 'Membership: start with soccer, open to the whole club', $b$**Lighthouse holds the license, so the membership rules are Lighthouse's: one decision by the executive director and the board, for the whole organization.** Who fills the membership can start small: soccer first, then any adult in any Lighthouse program.
**What the Liquor Code asks of a "club"** (§ 102, read 30 November 2026)
- A not-for-profit group; the sale of liquor "only secondary" to its main purpose
- Incorporated and in continuous existence for at least a year: **Lighthouse has been an organization since 1893**
- Occupies its quarters as owner or lessee: Lighthouse owns 199 East Erie Avenue
- Admits members "by written application, investigation and ballot"
- Holds regular meetings and runs its business "through officers regularly elected"
- May collect dues from elected members, and keeps the records the PLCB sets out
**Two kinds of member, both from soccer to start**
|Kind|Who|Dues|How they join
|**⚽ Playing member**|Men's and women's adult players|The $35 a month already paid through LeagueApps|The LeagueApps sign-up carries the application
|**🥁 Supporter member**|The supporters' group's paid core|The yearly supporter membership|Same: the sign-up is the application
|Not members|Youth players, anyone under 18|—|Kept off the members list
**How each test is met**
- **Written application:** one line on each sign-up: "I apply for membership in Lighthouse and agree to its bylaws and house rules."
- **Investigation:** 18+, ID, dues paid. Football Home already holds this from LeagueApps.
- **Ballot:** each month the membership committee votes the month's applicants in, as a group, and the minutes record it. The monthly supporters' night meeting can be that regular meeting.
- **Officers regularly elected:** an annual members' meeting elects the club officers (see Protecting Lighthouse for what they can and cannot do).
- **Records:** Football Home keeps the members list: application date, election date, kind, dues status (§ 5.72), and prints the names-and-addresses list the application needs.
**Turning club-wide**
1. The board adds the membership to Lighthouse's bylaws, for the whole organization.
2. Soccer fills it first: adult players and supporters give Lighthouse a real membership, meetings and elections to show the PLCB.
3. Adults from other programs, Barn Night regulars and neighbours join the same way. Nothing new to build.
**The catering club license doesn't depend on who the members are.** Its extra privilege is the bar at Barn rentals booked 24+ hours ahead by non-member groups. The membership is what makes Lighthouse a "club" at all.
**Why not a soccer-only club holding the license:** a new corporation waits a year before it can apply (Lighthouse already qualifies, since 1893), and the Barn's bar would belong to soccer, not Lighthouse. It stays the fallback if the attorney finds Lighthouse can't be the club.$b$),
 (6, 'Protecting Lighthouse from its members', $b$**Members get a vote on the club, never on Lighthouse.** The Liquor Code wants members admitted by ballot and officers elected; it doesn't say members must control the corporation. The bylaws draw that line, and the attorney drafts it.
**The line in the bylaws**
|Members can|Members cannot
|Elect the club officers or a club committee at the annual meeting|Elect or remove Lighthouse's board, or the executive director
|Run the monthly meeting and the membership ballot|Amend Lighthouse's bylaws or articles
|Spend the club budget the board gives them|Touch Lighthouse's property, accounts, staff, programs or contracts
|Plan member events and supporters' nights|Run the bar, hire bar staff, or hold the license
**How each risk is closed**
- **Control of the corporation.** Two tiers: Lighthouse's board stays as it is and keeps every corporate power; the members elect only the club officers, whose job the bylaws limit to membership, meetings and member events. Changes to the club rules need the board's approval.
- **Pennsylvania nonprofit law.** If "members" counted as members under the state's nonprofit law, they could claim rights such as voting on directors or bylaws, or seeing the books. The attorney designs the membership so it is membership for the Liquor Code without handing over that control. This is the first thing the attorney settles.
- **Property and money.** Members own nothing: no equity, no share of anything if the club closes (Lighthouse's assets stay with Lighthouse under its articles). Lighthouse owns the Barn; members can't sell, lease or mortgage it. Dues come in through LeagueApps into Lighthouse's account; the club gets a budget, never its own bank account.
- **The license.** Lighthouse holds it. The bar manager is Lighthouse staff named by the executive director, never an elected officer. Bar rules, hours and prices are Lighthouse's.
- **Who gets in, who stays.** The committee can refuse an application. Membership is yearly, ends when dues lapse, can't be passed on, and the board can suspend or expel for breaking house rules: serving minors, fights, letting non-members drink outside catered events.
- **Behaviour at the bar.** Members answer for their guests; RAMP-trained servers; ID checks; a written code of conduct signed at sign-up. Liquor liability insurance, and directors and officers insurance for the volunteer officers.
- **The way out.** The board can close the membership or give up the license at any time. If members ever want control of a bar, the answer is their own club leasing space, not Lighthouse.$b$)
) AS v(sort_order, heading, body)
WHERE p.code = 'catering-club-license'
  AND NOT EXISTS (SELECT 1 FROM proposal_sections s WHERE s.proposal_id = p.id AND s.heading = 'Protecting Lighthouse from its members');

-- Open questions: the membership ones.
UPDATE proposal_sections s SET body = replace(s.body, '**Contacts:**',
'- Can the executive director and the board add a membership (application, ballot, dues, elected club officers) to Lighthouse''s bylaws?
- Under Pennsylvania''s nonprofit law, can those be "members" for the Liquor Code without voting rights over the board or bylaws?
- Is a member-elected club committee enough for "officers regularly elected", with the board keeping the corporation?
- Does § 406 limit sales to members only, or members and guests, until the catering club license?
**Contacts:**')
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Open questions'
   AND s.body NOT LIKE '%nonprofit law, can those be%';

UPDATE proposal_sections s SET body = s.body || E'\n- [Pennsylvania Liquor Code (Act 21 of 1951), § 102 "Club"](https://www.legis.state.pa.us/WU01/LI/LI/US/HTM/1951/0/0021..HTM)'
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Sources'
   AND s.body NOT LIKE '%0021..HTM%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body, NULL, v.due, c.id, 1, '#projects/catering-club-license'
FROM (SELECT id FROM todo_categories WHERE name = 'Catering club license' ORDER BY id DESC LIMIT 1) c,
(VALUES
 ('Executive director + board: Lighthouse holds the license; soccer players and supporters are the first members, open to the whole club later', DATE '2026-12-15'),
 ('Attorney: membership that meets the Liquor Code without giving members control of Lighthouse (two tiers, PA nonprofit law)', DATE '2027-01-31'),
 ('Bylaws draft: membership by application and ballot, dues, club officers with limited powers, board keeps the corporation, suspend/expel', DATE '2027-03-31'),
 ('LeagueApps: membership application line + house rules on men''s, women''s and supporter sign-ups', DATE '2027-03-31'),
 ('Football Home: members list (applied, elected, kind, dues) and the monthly ballot in the minutes', DATE '2027-03-31')
) AS v(body, due)
WHERE NOT EXISTS (SELECT 1 FROM person_todos t WHERE t.category_id = c.id AND t.body LIKE 'Executive director + board: Lighthouse holds the license%');

COMMIT;
