-- 🥁 The supporters' group's working name: the Lighthouse Keepers (James 11/30: "supporters group name
-- 'Lighthouse Keepers' like a lh keeper helps keep the lh running and wards off danger for ships?").  A keeper
-- keeps the light burning and warns ships off the rocks: the supporters keep the club going for the neighbourhood.
-- Put to the first members to confirm at the first supporters' night (the group names itself).
BEGIN;
UPDATE proposals SET title = 'The Lighthouse Keepers: our supporters'' group',
       summary = replace(summary, 'a supporters'' group for Lighthouse,', 'the Lighthouse Keepers, a supporters'' group for Lighthouse,')
 WHERE code = 'supporters';
UPDATE proposal_sections s SET body = replace(s.body,
'**Lighthouse has served Kensington and Fishtown since 1893.** The supporters'' group is how the people around us carry that on.',
'**Lighthouse has served Kensington and Fishtown since 1893.** The supporters'' group is how the people around us carry that on.
**The name: the Lighthouse Keepers** (working name, for the first members to confirm). A lighthouse keeper keeps the light burning and warns ships off the rocks; the Keepers keep this club going for the neighbourhood. It doubles as football (keepers), and gives the scarves and banners their lines: "Keep the light burning", "Keepers since 1893".')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.heading = 'Summary';
UPDATE proposal_sections s SET body = replace(s.body,
'- **The name:** the group''s to choose; a shortlist to vote on?',
'- **The name:** "the Lighthouse Keepers" (James''s working name); the first members confirm it at the first supporters'' night.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'supporters' AND s.heading = 'Decisions';
COMMIT;
