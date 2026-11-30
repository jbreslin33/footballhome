-- 📣 Get fans stays its own (the club's) project, with the supporters' help marked where we need it (James 11/30:
-- "so i think the fans thing is now a supporters group job lol" · "but can remain its own project but we need help
-- of supporters").  A section listing where the group helps and what stays with the club; the to-dos where they
-- help carry "🥁 Supporters help:" and what with.  Also fixes the APSL to-do still saying Saturday-morning / 11 AM
-- (rodeo days are 2 PM since mig 4105).
BEGIN;

-- The new section goes after "A supporter culture" (13): shift 14.. by one, then place it.
UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 14;
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 114;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 14, 'Where we need the supporters', $b$Getting fans is the club's project, but the supporters' group (🥁 its own project) is the biggest help we have: supporters bring supporters. Until the group forms (its first officers by the end of March), all of it is the club's.
|The supporters help with|The club keeps
|**The noise:** the dugout end, the drum, the chants, the flags, the march out at kickoff|**Leagues and dates:** home dates, the conference's Saturday kickoff, Plan B Sundays
|**Bringing people:** everyone brings someone; the monthly nights; the pickup players and their own circles|**Ramiro:** the dates, the 2 PM opening act, the fee or share
|**Telling people:** their Instagram, posters in the bars, barbers and delis, the free-ticket QR at the rodeo, inviting the Sons of Ben|**Legal and safety:** the PLCB, the city, insurance, the BYOB zone rules and the sober person in charge, the security booth
|**The fans' choices:** the scarf vote, the walk-out song, man of the match, theme days|**Money:** tickets ($10, kids free), sponsors, memberships in LeagueApps, the money report
|**Match days:** welcoming people, the kids' zone and half-time challenge, Autograph Alley, the head count|**The ground:** the field, the dugout and gazebo fencing, the Barn and its rentals
Each to-do the supporters can help with says so ("🥁 Supporters help").$b$
FROM proposals p WHERE p.code = 'get-fans';

UPDATE person_todos t SET body = t.body || ' · 🥁 Supporters help: ' || v.help
  FROM proposals p, (VALUES
    ('Run the fans'' vote%',                    'they run the vote'),
    ('Order the scarves%',                      'the design is theirs'),
    ('Pick the theme days%',                    'ideas and the community nights'),
    ('Neighbourhood partners%',                 'posters round the bars, barbers and delis; the bar for the march'),
    ('Season preview to the Northeast Times%',  'invite the Sons of Ben, post it everywhere'),
    ('Tell everyone the home games%',           'their Instagram, flyers, everyone brings someone'),
    ('Plan the youth walk-out%',                'hands on the day'),
    ('Kids'' zone and half-time challenge%',    'run the half-time challenge'),
    ('Match-day kit%',                          'the noise, the announcer''s helpers, the clicker'),
    ('First home game = dress rehearsal%',      'welcoming, the head count'),
    ('Count every home game%',                  'the clicker at every game')
  ) AS v(pat, help)
 WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE v.pat AND t.body NOT LIKE '%🥁 Supporters help%';

UPDATE person_todos t SET body = 'APSL: ask the conference for Saturday kickoffs at 2 PM on rodeo days; send home dates (rodeo weekends = Sat 2 PM, or Sunday; every other APSL home game a big game)'
  FROM proposals p WHERE p.code = 'get-fans' AND t.category_id = p.todo_category_id AND t.body LIKE 'APSL: ask the conference for Saturday-morning kickoffs%';

COMMIT;
