-- 📣 Get fans: the gazebos behind the dugout join the BYOB zone (James 11/30: "there are also gazebos in back of
-- dugout" · "yes add the gazebos to the dugout zone").  Dugout + gazebos = one 21+ space: the back openings lead
-- into the gazebo area instead of being blocked; the area behind is roped or fenced so the front-path entrance by
-- the security booth stays the only way in, and the fence is what keeps kids out of the back.  Replaces "runs on
-- along the fence" as the overflow.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'- **The BYOB zone is the dugout:** bring your own, sit on the benches by the heaters, watch over the wall. 21 and over. **One way in:** the entrance on the front path, where the wristbands are checked, with the security booth right there. The openings at the back are blocked off on big-game days, and someone keeps an eye that no kids go round the back. When it fills, the zone runs on along the fence beside it. Away from the youth, the walk-out and the kids'' zone.',
'- **The BYOB zone is the dugout and the gazebos behind it:** bring your own, sit on the benches by the heaters and watch over the wall, or spread out under the gazebos. 21 and over. **One way in:** the entrance on the front path, where the wristbands are checked, with the security booth right there. The dugout''s back openings lead through to the gazebos, and the gazebo area is roped or fenced all round, so nobody gets in from the back and no kids wander in. Away from the youth, the walk-out and the kids'' zone.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The dugout: tailgate and supporters'' home';
UPDATE proposal_sections s SET body = replace(replace(replace(s.body,
'- **Where:** **the dugout**: benches, heaters, shade, four-foot walls to watch the game over, next to the security booth. When it fills, the zone runs on beside it. Away from the youth, the walk-out and the kids'' zone. Marked on the Field Planner.',
'- **Where:** **the dugout and the gazebos behind it**, one space: the dugout''s benches, heaters, shade and four-foot walls to watch the game over, and the gazebos for room and shade when it fills; next to the security booth. Away from the youth, the walk-out and the kids'' zone. Marked on the Field Planner.'),
'- **Getting in:** 21 and over, ID checked and a wristband at the dugout''s front-path entrance, the only way in: the back openings are blocked off and watched so no kids go round the back. Entry to the zone is free.',
'- **Getting in:** 21 and over, ID checked and a wristband at the dugout''s front-path entrance, the only way in. The gazebo area behind is roped or fenced all round, so the back openings lead only into the zone and no kids go round the back. Entry to the zone is free.'),
'- **In the zone:** cans and plastic only, no glass; coolers welcome; the dugout''s benches and heaters; grills outside it where it''s safe; bins and recycling.',
'- **In the zone:** cans and plastic only, no glass; coolers welcome; the dugout''s benches and heaters, the gazebos'' shade; grills where it''s safe; bins and recycling.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'BYOB zone on our days';
UPDATE proposal_sections s SET body = replace(s.body,
'the dugout as the tailgate section (benches, heaters, shade, by the security booth)',
'the dugout and the gazebos behind it as the tailgate section (benches, heaters, shade, by the security booth)')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'All the ideas';
UPDATE person_todos t SET body = 'Mark the BYOB tailgate zone on the Field Planner: the dugout + the gazebos behind it, the rope/fence line round the gazebos, the one front-path entrance by the security booth (near the toilets, away from the youth, the walk-out and the kids'' zone)'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Mark the dugout as the BYOB tailgate section%';
UPDATE person_todos t SET body = replace(t.body, 'back openings blocked off, cans only', 'the gazebo area roped or fenced, cans only')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Write the BYOB zone rules%';
UPDATE person_todos t SET body = replace(t.body, 'and get what blocks the back openings', 'and get the rope or fencing for round the gazebos')
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Write the BYOB zone rules%';
COMMIT;
