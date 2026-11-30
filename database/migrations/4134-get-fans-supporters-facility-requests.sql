-- 📣 Get fans: the supporters can ask for free use of the club's facilities, granted through Julian (James 11/30:
-- "but the group can propose use of facilities for free and we can grant them that via Julian etc").  A paid
-- rental still comes first (Barn rentals are club money).
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'and the club can step in, or end the arrangement, if the rules are broken.',
'and the club can step in, or end the arrangement, if the rules are broken. **The group can ask for free use of the club''s facilities** (the Barn, the Cabin, the dugout, a pitch) for its meetings, watch parties and events: the request goes to **Julian**, and the club grants it free whenever no paid rental has the space.')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';
COMMIT;
