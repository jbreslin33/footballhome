-- 📣 Get fans: the supporters run their own group, but on site they are under Lighthouse's watch and rules (James
-- 11/30: "obviously they are under watch of lh while on site").
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'The club gives the room and the dugout end; the group runs itself.',
'The club gives the room and the dugout end; the group runs itself. **On site they are under Lighthouse''s watch and rules:** the club''s house rules and the BYOB zone rules apply, the club''s person in charge has the final say on match days and at meetings, and the club can step in, or end the arrangement, if the rules are broken.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
COMMIT;
