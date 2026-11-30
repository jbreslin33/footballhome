-- 🥁 The LeagueApps page words on the supporters' project (James 11/30: "i need a blurb for info for la" ·
-- "put the infromatoin in the same section on fh for me to copy to la").  A section on #projects/supporters,
-- right after "from sign-up to section": what to set in LeagueApps (dup of the free pickup programme) and
-- the description to paste.  Same words as the ad (mig 4152) and the lead messages (mig 4154).
BEGIN;
UPDATE proposal_sections s SET sort_order = s.sort_order + 1
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.sort_order >= 3;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 3, 'LeagueApps page: copy this',
'**Set up in LeagueApps:** duplicate the free pickup programme, then change:
- **Name:** Lighthouse Keepers — Founding Member
- **Price:** $0
- **Questions:** keep the waiver; drop anything player-only (position, date of birth if it lets you)
- Send the programme''s link to Claude: it goes in FH as the supporters'' programme (never counted as a player), and the ad and the #leads messages link to it.

**Description (paste from here down):**

**Lighthouse Keepers — Founding Member (free)**

Lighthouse has served Kensington and Fishtown since 1893. The Lighthouse Keepers are our new supporters'' section, for people who want to stand behind this club and this neighbourhood.

A lighthouse keeper keeps the light burning and warns ships off the rocks. The Keepers keep this club going for the neighbourhood.

**What it is**
- The dugout end at every home game on our own ground, from our first home games in spring 2027 (men, women and youth).
- A monthly supporters'' night at the club: a game on TV, food and a short meeting, open to anyone.
- Run by the members: you elect your own officers and write your own rules, with the club''s backing.

**Founding Members join free.**
Nothing to pay now. Dues and the members'' scarf come later, once the members vote on them. Founding Members are the people who start it.

**What happens next**
Register here and we''ll text you the date and place of the first meet-up before the season.

Questions? Text the club at (215) 769-9197.'
  FROM proposals p WHERE p.code = 'supporters';
COMMIT;
