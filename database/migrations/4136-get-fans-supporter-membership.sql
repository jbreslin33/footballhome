-- 📣 Get fans: a paid supporter membership (James 11/30: "can we charge membership as a supporter?" · "would weed
-- out the unserious" · "sons of ben has membership right?").  The supporters' nights stay open to anyone (the
-- recruiting); the paid membership is the committed core: vote, officers, the kit, big-game entry.  Never beer or
-- access to beer (PLCB: a fee tied to alcohol is a sale; a paid members-only drinking area looks like a bottle
-- club).  Sold by the club through LeagueApps; the group gets a budget.  Model: Sons of Ben (Philadelphia Union
-- supporters), a 501(c)(3) with a yearly membership kit (membership scarf, pin; past kits stickers, patches, flags,
-- a discount coin), discounts at their tailgates, money to local causes incl. youth soccer — sonsofben.com/faq and
-- their 2026 Givebutter membership page, read 30 Nov 2026.  Price left to James.

BEGIN;

UPDATE proposal_sections s SET body = replace(s.body,
'7. **They take it over:**',
'7. **Supporter membership, paid, yearly.** The nights are open to anyone; the membership is for the ones who mean it, and the fee weeds out the unserious. **Members get:** the members'' kit (the membership scarf and a pin, like Sons of Ben''s), a vote at the meetings and the right to stand as an officer, free entry to every big game, members'' seats in the stand, first call on trips, banners and events, their names on a members'' board at the club. **Members never buy beer or access to beer:** the supporters'' nights and the dugout BYOB zone stay open to every 21+ adult, member or not. **The club sells it through LeagueApps,** so the money is the club''s, shown against the youth program, and the group gets a budget from it for drums, banners and flags. Price: James''s call; cheap enough never to stop a real supporter, and it pays for itself if it covers the big games. The model is the Sons of Ben (the Union''s supporters): a 501(c)(3) whose yearly membership brings a kit and tailgate discounts and pays for local causes, youth soccer among them.
8. **They take it over:**')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'The supporters'' group: from sign-up to section';

UPDATE proposal_sections s SET body = replace(s.body,
'|**Members**|A yearly club membership: a scarf, a members'' night, a say in the club (Hub City FC in the NPSL sells founding memberships and runs a supporters'' trust with an annual members'' meeting)',
'|**Members**|The yearly supporter membership, sold through LeagueApps: the kit, a vote, big-game entry, members'' seats (see The supporters'' group). Like Sons of Ben''s membership, and Hub City FC''s founding members and supporters'' trust')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Why fans: money for the club and the youth';

UPDATE proposal_sections s SET body = replace(s.body,
'- **Membership:** do we sell a yearly club membership in 2027, and what comes with it?',
'- **Supporter membership:** yes, paid and yearly (decided 30 November). Still open: the price, and what is in the kit?')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'Decisions';

UPDATE person_todos t SET body = 'Open 2027 supporter memberships in LeagueApps (price, the kit: membership scarf + pin; vote, big-game entry, members'' seats; never beer) so the money is in before April'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'Open 2027 memberships%';

COMMIT;
