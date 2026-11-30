-- 🥁 The supporters' group becomes its own project, first on 🗂 Projects (James 11/30: "i think supporters group
-- should be its own project" · "i am thinking and hoping that it is most important thing and can catapult us").
-- New project 'supporters' with its own ✅ to-do box (🥁 Supporters' group); the two supporters' sections move over
-- from Get fans (sign-up to section; how US groups do it), the nine supporters' to-dos move with them and link to
-- #projects/supporters.  Get fans keeps a pointer and its rows/decisions point across.

BEGIN;

INSERT INTO todo_categories (name, icon, sort_order) VALUES ('Supporters'' group', '🥁', 12);

INSERT INTO proposals (code, icon, title, summary, status_code, as_of, sort_order, kind, todo_category_id)
SELECT 'supporters', '🥁', 'The Lighthouse supporters'' group',
       'From James Breslin: a supporters'' group for Lighthouse, the thing that can carry the club: monthly supporters'' nights open to anyone, a paid yearly membership for the committed core, elected officers, the dugout end on big-game days. Run by its members, under the club''s watch on site.',
       'in_progress', DATE '2026-11-30', 0, 'project', id
  FROM todo_categories WHERE name = 'Supporters'' group' ORDER BY id DESC LIMIT 1;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 1, 'Summary', $b$From James Breslin.
**This is the most important thing we can build.** A supporters' group is what turns a club into the neighbourhood's club: people who come every home game, bring others, sing, and back the club with their money and their time. Every club at our level that took off (Detroit City, Annapolis, Chattanooga) had one at its heart.
**Lighthouse has served Kensington and Fishtown since 1893.** The supporters' group is how the people around us carry that on.
**What it is**
- **A supporters' night once a month at the club,** open to anyone, free: food on the grill, bring your own beer, a pro game on the TV, a short meeting. The night is how the group grows.
- **A paid yearly membership** for the ones who mean it: the kit, a vote, the right to stand as an officer, free entry to every big game, members' seats. The fee weeds out the unserious. Never beer or access to beer.
- **Elected officers** (chair, secretary, treasurer if needed, capo) and a one-page set of rules the group writes itself.
- **The dugout end** on big-game days: the pre-game in the dugout, the march out at kickoff, the BYOB zone in the dugout and the gazebos behind it.
- **Run by its members, under Lighthouse's watch on site.** The group can ask for free use of the club's facilities through Julian.
How it fits with getting fans to games: see the 📣 Get fans project.$b$
FROM proposals p WHERE p.code = 'supporters';

-- Move the two supporters' sections from Get fans (14, 15) to the new project (2, 3).
UPDATE proposal_sections s SET proposal_id = (SELECT id FROM proposals WHERE code = 'supporters'), sort_order = s.sort_order - 12
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans'
   AND s.heading IN ('The supporters'' group: from sign-up to section', 'How US supporters'' groups do it: dues, perks, governance');

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 4, 'Decisions', $b$- **Who leads it** until the first election?
- **The name:** the group's to choose; a shortlist to vote on?
- **The supporters' night:** which night of the month, and where first (the Barn if free, the Cabin, the dugout)?
- **Membership price** (US groups charge $25 to $50 a year with a kit; ours adds big-game entry), and **what's in the kit** (a membership scarf and a pin, like Sons of Ben)?
- **The ad:** the words (draft in From sign-up to section), the neighbourhoods we name, and the photo; switch it on in January or wait for March?$b$
FROM proposals p WHERE p.code = 'supporters';

-- Close the gap in Get fans (16.. → 14..) and leave a pointer in the supporter culture section.
UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 16;
UPDATE proposal_sections s SET sort_order = s.sort_order - 102
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 116;

UPDATE proposal_sections s SET body = replace(replace(s.body,
'(see The supporters'' group: from sign-up to section)', '(see the 🥁 Supporters'' group project)'),
'(see The supporters'' group)', '(see the 🥁 Supporters'' group project)')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans';

UPDATE proposal_sections s SET body = s.body || E'\n**The supporters'' group is its own project now:** 🥁 Supporters'' group, first on 🗂 Projects. Sign-up, the monthly nights, membership, officers, the ad.'
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'A supporter culture at Lighthouse';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Supporter membership:** yes, paid and yearly (decided 30 November). Still open: the price (US groups charge $25 to $50 a year with a kit; ours adds big-game entry), and what is in the kit?',
'- **Supporter membership:** yes, paid and yearly (decided 30 November); price and kit are decided in the 🥁 Supporters'' group project.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';
UPDATE proposal_sections s SET body = replace(s.body,
'- **Supporters'' group:** who leads it, and where the march starts?',
'- **Supporters'' group:** see the 🥁 Supporters'' group project.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

-- Move the supporters' to-dos.
UPDATE person_todos t SET category_id = (SELECT todo_category_id FROM proposals WHERE code = 'supporters'),
                          link = '#projects/supporters'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id
   AND (t.body LIKE 'Find the first five%' OR t.body LIKE 'Open 2027 supporter memberships%'
     OR t.body LIKE 'Approve or rewrite the supporters''%' OR t.body LIKE 'Supporters'' sign-up:%'
     OR t.body LIKE 'Decide whether to switch on the supporters''%' OR t.body LIKE 'First supporters'' meet-up%'
     OR t.body LIKE 'Supporters'' first officers''%' OR t.body LIKE 'Start the supporters'' group now%');
UPDATE person_todos t SET body = replace(t.body, ', membership, supporters'' group lead', '')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Make the Get fans decisions%';

COMMIT;
