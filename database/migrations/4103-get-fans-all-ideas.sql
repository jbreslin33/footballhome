-- 📣 Get fans: every idea for getting people to games, in one section of the project (James 11/30: "so what are
-- all your ideas to get people to games put them in project").  Ideas already in the plan are marked "in plan";
-- the rest are new.  Six new ideas have lead time before April, so they get dated to-dos too.  The month-by-month
-- table is dropped from the plan: the live checklist at the top of #projects/get-fans is the one list now.
--
-- Section order after this: 1 Summary, 2 The plan (points at the checklist), 3 All the ideas, 4 Every home game,
-- 5 BYOB, 6 Why fans, 7 Other clubs, 8 Supporter culture, 9 Rodeo days, 10 Spring, 11 Rodeo Saturday, 12 Plan B,
-- 13 Bringing the rodeo crowd, 14 Other big days, 15 What to check, 16 Counting, 17 Decisions.

BEGIN;

UPDATE proposal_sections s SET sort_order = s.sort_order + 100
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 3;
UPDATE proposal_sections s SET sort_order = s.sort_order - 99
  FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order >= 103;

UPDATE proposal_sections s SET body = $b$The live checklist is at the top of this page: every step, its due date, done or not. The same items are in ✅ To do under 📣 Get fans, each showing from the start of its month.
**The order:** December, the legal answers and the decisions. January, the leagues and the first supporters. February, scarves, sponsors, house rules, match-day kit, theme days. March, tell everyone and get the field ready. April, the first home games.$b$
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.sort_order = 2;

INSERT INTO proposal_sections (proposal_id, sort_order, heading, body)
SELECT p.id, 3, 'All the ideas', $b$Every idea for getting people to our games, grouped. "In plan" means it is already in the checklist or the sections below. Cost: free, $ (under about $200), $$ (more, or needs a sponsor).
**Tell people**
|Idea|How|Cost|Status
|**A text before every home game**|FH already texts members who opted in. One text to every member and youth parent: who we play, when, free, bring someone|Free|New
|**Every player brings three**|Each rostered player invites three people. Count who brought the most; a prize at the end of the season|Free|New
|**School handouts**|The #flyers school handout, with the home games on it. A "school day": a school's kids and families in free, the school named on the announcer|Free|New
|**Posters on the block**|Barbers, delis, bars, churches and shops near the field: a poster with every home game, and a shop that sponsors gets its name on it|$|New
|**Every community our players come from**|A night for each: the flags of our players' countries, their community groups, WhatsApp groups, radio and churches told first|Free|New
|**Ramiro's crowd**|The rodeo's channels, announcer and flyers|Free|In plan
|**Instagram every week**|The match-day card FH already makes, player introductions, clips from the game film, a countdown, collaborations with the opponent's account|Free|New
|**Local papers and soccer media**|Northeast Times, the Philly Soccer Page and local podcasts: a season preview and the home schedule|Free|New
|**Union fans**|Invite the Sons of Ben on weekends the Union are away; watch parties for Union away games at the Barn|Free|New
|**Free event listings**|Facebook events, Nextdoor, Patch, the city's event calendars: every home game listed|Free|New
|**Free tickets with a QR code**|A free 🎟 ticket for every home game gives us a list of who came, to text next time (with their consent) and to show sponsors|Free|New
**Make the day worth it**
|Idea|How|Cost|Status
|**Doubleheaders and festival days**|Youth in the morning, then the women, then the men, on one day. One trip, more to watch, every family stays|Free|New
|**Kids' zone**|Face paint, a small goal and a "beat the keeper" game, a bounce house on big days|$–$$|New
|**Half-time challenge**|A fan's shot from halfway or at the crossbar for a sponsor's prize|$|New
|**Ball kids and walk-out kids**|Youth players fetch the balls and walk out with the men|Free|In plan (walk-out)
|**Tailgate**|BYOB on our own land, grills, food trucks, the lot open two hours before|$|In plan (BYOB, with the legal checks)
|**Food**|Ramiro's vendors or a food truck at every game; a share of sales to the club|Free|In plan
|**Music and an announcer**|A DJ or a local band, line-ups and goals called, a youth player sings the anthem|$|In plan (announcer)
|**Theme days**|1893 Heritage Day in old kits, Youth Day, a night for each community, first responders, Fan Appreciation, derby days against nearby clubs|$|New
|**Season opener and closing party**|The first home game as the big launch, and an end-of-season party at the Barn|$|New
|**Meet the players**|Autograph Alley after every game; the players clap the stand|Free|In plan
|**Comfort**|Shade tents, portable toilets, enough seats, signs from the street to the field and to parking, a cheap scoreboard|$$|New
|**A raffle or 50/50**|Money for the youth. Pennsylvania needs a county small-games-of-chance licence for a nonprofit raffle, so check first|$|New
**Belong**
|Idea|How|Cost|Status
|**Supporters' group, the march, the drum**|The first five to ten, their own section|$|In plan
|**Members**|A yearly membership with a scarf and a members' night|$|In plan
|**Come five times, get the scarf**|The free QR ticket counts visits; the fifth gets a scarf|$|New
|**Fans choose things**|The scarf, the group's name, the walk-out song, the fans' man of the match|Free|In plan
|**Alumni**|An alumni day and an old-timers' game: more than 130 years of Lighthouse players|Free|New
|**Each player's people**|Families, partners, workmates, the player's employer and church, asked by the player himself|Free|New
|**The girls at the women's games**|Our girls' teams come as a group, walk out with the women|Free|New
|**Pickup on game day**|A pickup tournament before or after a home game: our hundred-plus pickup players are already a crowd|Free|In plan (pickup told about every game)
**Partners**
|Idea|How|Cost|Status
|**A sponsor's giveaway**|The first 100 fans get something from a sponsor: a scarf, a drink voucher, a ball|$$ (sponsor pays)|New
|**A business night**|A local business brings its staff and families; its name on the announcer and the posts|Free|New
|**Other leagues and clubs nearby**|Adult rec leagues, running clubs, youth clubs: a free day for their members|Free|New
**Know what works**
|Idea|How|Cost|Status
|**Head count and "how did you hear?"**|A clicker every game, and one question at the gate or on the QR ticket|Free|In plan
|**Compare days**|Rodeo Saturdays against normal Sundays, festival days against single games, theme days against plain ones|Free|In plan
**Not now:** live streaming. It builds an audience and sponsors like it, but it can keep people at home. Try it once the crowd is real.$b$
FROM proposals p WHERE p.code = 'get-fans';

-- New ideas with lead time before April: James's to-dos, same box and link.
INSERT INTO person_todos (person_id, body, remind_at, due_on, category_id, assigned_by_person_id, link)
SELECT 1, v.body, (v.starts + TIME '09:00') AT TIME ZONE 'America/New_York', v.due, p.todo_category_id, 1, '#projects/get-fans'
FROM proposals p,
(VALUES
 ('Raffle / 50/50: check the county small-games-of-chance licence for a nonprofit', DATE '2027-01-04', DATE '2027-01-31'),
 ('Pick the theme days for the April–June home games (1893 Heritage, Youth Day, community nights, derby days) and the first festival day (youth + women + men)', DATE '2027-02-01', DATE '2027-02-15'),
 ('Free 🎟 QR tickets for every home game: visits counted, "how did you hear?", texts next time with consent', DATE '2027-02-01', DATE '2027-02-28'),
 ('Neighbourhood partners: posters in barbers, delis, bars, churches; a bar for the march; a business night', DATE '2027-02-01', DATE '2027-02-28'),
 ('Season preview to the Northeast Times, the Philly Soccer Page and local podcasts; invite the Sons of Ben', DATE '2027-03-01', DATE '2027-03-15'),
 ('Kids'' zone and half-time challenge for the first home game, with a sponsor''s prize', DATE '2027-03-01', DATE '2027-03-31')
) AS v(body, starts, due)
WHERE p.code = 'get-fans' AND p.todo_category_id IS NOT NULL;

COMMIT;
