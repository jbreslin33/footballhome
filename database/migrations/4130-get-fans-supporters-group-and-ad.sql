-- 📣 Get fans: the supporters' group, from sign-up to section, and the Instagram ad that finds them — PROPOSED,
-- not live (James 11/30: "so also would an ad asking for supporters work on insta" · "so they signup as supporters
-- to be contacted etc to form a group?" · "yes add it. and don't make live yet. put it in the ads section as
-- proposed right?" · "its gotta be organic and not seem sales like and hokey. its gotta be strong in its beliefs
-- of what it is." · "classy. the club is the most historic in the usa imo" · "it can use that but not over
-- bearing").  The heritage line rests on project_heritage_claim_basis: "America's oldest active soccer club"
-- (soccer since 1897; Pittsburgh Beadling 1898).  The ad's words below are a DRAFT for James; once approved they
-- become message_templates rows (meta_ad_caption / meta_context_card / meta_thank_you, key supporters) and the ad
-- is created PAUSED in Meta by scripts/ads/create-ad.js, so it sits in Ads → 📋 Pending approval until he
-- switches it on.  Nothing is sent to Meta by this migration.

BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 14;
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 114;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 14, 'The supporters'' group: from sign-up to section', $b$**How it forms**
1. **Sign up.** A short form: name, phone (with consent to texts), and "How do you want to be part of it?": every home game, the drum and the chants, flags and banners, helping run it.
2. **Into FH.** Each sign-up lands in #leads marked as a supporter, with its own welcome text.
3. **First meet-up** in the winter: a Premier League or Union watch party, or a winter indoor game. Where the group actually forms.
4. **Their own group chat,** so they talk to each other, not just to the club.
5. **They take it over:** the name, the leader, the scarf vote, who carries the drum and the flags; their end at the dugout and the march out at kickoff for the first April big game.
**Where the sign-up lives:** one link and QR code, sent by every player to his own people (they come first), on flyers, at the rodeo, in the club's Instagram bio, and in the ad.
**The ad (proposed, not live).** An Instagram ad that finds people beyond our own circles: homes within a few miles of the complex, ages about 21 to 45, people who follow the Union, the Premier League, Liga MX and our players' national teams. It is built paused and sits in Ads → 📋 Pending approval; it runs only when James switches it on (January for the group; March for the first big games). Budget: a small test, a few dollars a day for two weeks, then judge by cost per sign-up.
**How it must sound:** organic, never sales-like or hokey; classy; sure of what it is. The history is there, quietly: once, not shouted. Real photos of our ground and our players, not a graphic with badges.
**Draft words (for James to approve or rewrite):**
- **Caption:** "Lighthouse, Philadelphia. America's oldest active soccer club. This spring we're forming a supporters' section: the dugout end, every home game, on our own ground. It isn't a fan club and there's nothing to buy. It's for people who want to stand behind this club. Leave your name and we'll tell you when we first meet."
- **Form, first card:** "The Lighthouse supporters' section." "Your name and number. We'll text you when and where we meet before the season."
- **Form, thank-you:** "Thank you." "We'll be in touch before the first meet-up. See you at the dugout end."
**What FH needs before the ad runs:** a supporters lead-form funnel (sign-ups marked and texted as supporters) and the supporter list in #leads. Built only when the ad is about to be created.$b$
FROM proposals p WHERE p.code = 'get-fans';

UPDATE proposal_sections s SET body = replace(s.body,
'- **A supporters'' group.** Five to ten men''s players'' friends and families to start, with a name, a drum, a flag and a section of the stand that is theirs. The club gives them the space and the scarves; they give the noise.',
'- **A supporters'' group.** Five to ten men''s players'' friends and families to start, then whoever the sign-up and the ad bring (see The supporters'' group: from sign-up to section), with a name, a drum, a flag and the dugout end that is theirs. The club gives them the space and the scarves; they give the noise.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'A supporter culture at Lighthouse';

UPDATE proposal_sections s SET body = replace(s.body,
'|**Instagram every week**|',
'|**A supporters'' ad on Instagram**|Finds people beyond our circles for the supporters'' group: organic, classy, sure of itself; built paused, switched on by James|$|Proposed (see The supporters'' group)
|**Instagram every week**|')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'All the ideas';

UPDATE person_todos t SET body = 'Find the first five to ten supporters by asking: players'' friends, families, workmates; a leader, a name; send them the supporters'' sign-up link'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Find the first five%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body,
       CASE WHEN v.starts IS NULL THEN NULL ELSE (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York' END,
       v.due, p.todo_category_id, 1, '#projects/get-fans'
FROM proposals p,
(VALUES
 ('Approve or rewrite the supporters'' ad words and pick the photo (a real one of our ground or players)', NULL::date, DATE '2026-12-31'),
 ('Supporters'' sign-up: FH lead-form funnel + share link and QR; create the ad PAUSED in Meta so it sits in Ads → Pending approval', DATE '2027-01-04', DATE '2027-01-10'),
 ('Decide whether to switch on the supporters'' ad (small test, two weeks, judge by cost per sign-up)', DATE '2027-01-04', DATE '2027-01-15'),
 ('First supporters'' meet-up (watch party in the Barn or a winter indoor game) and their group chat', DATE '2027-02-01', DATE '2027-02-28')
) AS v(body, starts, due)
WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;

COMMIT;
