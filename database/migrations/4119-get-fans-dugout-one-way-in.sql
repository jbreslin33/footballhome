-- 📣 Get fans: the dugout's entrances (James 11/30: "we also can monitor who goes in and out of dugout as it has 1
-- entrance in front path but also ones in back but we can block them off or make sure kids don't go around back").
-- One way in for the BYOB zone: the front-path entrance, where the wristband check is; the back openings blocked
-- off, and someone making sure no kids go round the back.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'21 and over, wristbands checked at its entrance, the security booth right there.',
'21 and over. **One way in:** the entrance on the front path, where the wristbands are checked, with the security booth right there. The openings at the back are blocked off on big-game days, and someone keeps an eye that no kids go round the back.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The dugout: tailgate and supporters'' home';
UPDATE proposal_sections s SET body = replace(s.body,
'- **Getting in:** 21 and over, ID checked at the zone''s entrance, a wristband. Entry to the zone is free.',
'- **Getting in:** 21 and over, ID checked and a wristband at the dugout''s front-path entrance, the only way in: the back openings are blocked off and watched so no kids go round the back. Entry to the zone is free.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';
UPDATE person_todos t SET body = replace(t.body, 'Write the BYOB zone rules from the December answers (21+ wristbands, cans only, hours, the sober person in charge)',
  'Write the BYOB zone rules from the December answers (21+ wristbands at the front-path entrance, back openings blocked off, cans only, hours, the sober person in charge) and get what blocks the back openings')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Write the BYOB zone rules%';
COMMIT;
