-- 5179 — 🥂 Catering club license: the quota — we may have to BUY an existing club license (owner 11/30: "someone
-- said there are limited licences. like we would have to purchase one. is this true?").
-- Liquor Code § 461(a), read verbatim 2026-11-30: "No additional restaurant, eating place retail dispenser or club
-- licenses shall be issued within a county" when restaurant + eating-place licenses exceed one "for each three
-- thousand inhabitants in the county"; when counting, "club licenses shall not be considered".  Exemptions: public
-- venues, performing arts facilities, CCRCs, golf courses, racetracks; § 461.1 veterans' units.  Catering club
-- licenses aren't named in § 461.  NOT checked: Philadelphia's current count (almost certainly over), transfer
-- rules for club licenses (§§ 468, 472.1), prices.  Attorney / PLCB Bureau of Licensing confirm.
BEGIN;

UPDATE proposal_sections s SET body = replace(s.body, '**Biggest open question:**',
'**Licenses are limited:** Philadelphia is almost certainly over the state quota (one restaurant license per 3,000 residents), and in a county over quota no new club license is issued (§ 461). So Lighthouse probably buys an existing club license from a club that is closing or selling, has it transferred to the Barn, then exchanges it for the catering club license. The price is the big unknown cost.
- **Biggest open question:**')
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Summary'
   AND s.body NOT LIKE '%Licenses are limited:%';

UPDATE proposal_sections s SET body = replace(s.body,
'- Are club licenses outside the Philadelphia County quota, so no license is bought at auction?',
'- **The quota:** is Philadelphia over the § 461 limit (almost certainly), so no new club license and Lighthouse must buy and transfer an existing one? Does the bar apply to the catering club exchange too (§ 461 doesn''t name catering clubs)?
- Which Philadelphia clubs are closing or selling a club license, at what price, and what does a club-to-club transfer to the Barn need?')
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Open questions';

UPDATE proposal_sections s SET body = replace(s.body, '|Distance rule',
'|**Quota: no new club licenses in Philadelphia** (§ 461), so an existing club license must be bought and transferred|High|Cost of buying one; finding a seller; a transfer application with its own posting and protest window|Attorney confirms first; ask VE, the Ukrainians, Phoenix and Danubia and the attorney about clubs selling; budget for the purchase
|Distance rule')
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Risks'
   AND s.body NOT LIKE '%Quota: no new club licenses%';

UPDATE proposal_sections s SET body = replace(s.body, '|Club license (C) fees|',
'|**Buying an existing club license** (quota, § 461)|One-time|Market price, unknown: the biggest cost; attorney and peer clubs
|Club license (C) transfer fees|')
  FROM proposals p
 WHERE p.id = s.proposal_id AND p.code = 'catering-club-license' AND s.heading = 'Costs'
   AND s.body NOT LIKE '%Buying an existing club license%';

INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, 'Quota: confirm with the attorney / PLCB that Philadelphia needs a bought club license; ask the peer clubs who is selling and at what price', NULL, DATE '2027-01-31', c.id, 1, '#projects/catering-club-license'
  FROM (SELECT id FROM todo_categories WHERE name = 'Catering club license' ORDER BY id DESC LIMIT 1) c
 WHERE NOT EXISTS (SELECT 1 FROM person_todos t WHERE t.category_id = c.id AND t.body LIKE 'Quota: confirm%');

COMMIT;
