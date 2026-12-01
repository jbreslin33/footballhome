-- 5205 — ✅ To do: the list shows a title only; Open shows the rest.
--
-- Owner 2026-12-01: "the todo list should just have a title the definiation should come on 'Open'" ·
-- "right now it takes up too much space".
--   person_todos.title   short name shown on the list row (NULL = the body, cut to one line).
--   The row is title + [Open ›] + [✓ Done]; Open unfolds the body (the definition), the notes
--   (by / from / 📞 …), 📖 Routine, ➡ Go there (the link, was "➡ Open") and ✕.
--   Backfill: every open item longer than one line gets a title.
BEGIN;

ALTER TABLE person_todos ADD COLUMN IF NOT EXISTS title text
    CHECK (title IS NULL OR length(title) BETWEEN 1 AND 80);

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'Event Center', v.label, 'event_center', v.tier, v.body, true, v.so
  FROM (VALUES ('To-do: show the item''s details', 'todo_more', 'Open ›', 969),
               ('To-do: hide the item''s details', 'todo_less', 'Close', 970)) v(label, tier, body, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'event_center' AND m.tier = v.tier);

UPDATE message_templates SET body = '➡ Go there'
 WHERE kind = 'event_center' AND tier = 'todo_open' AND body = '➡ Open';

UPDATE person_todos t SET title = v.title
  FROM (VALUES
    (73,  'PPR U12 registration paperwork'),
    (82,  'PLCB advisory opinion: BYOB zone'),
    (83,  'City: bottle clubs + BYOB permit'),
    (84,  'Insurance: liquor liability'),
    (85,  'League alcohol rules'),
    (86,  'Ramiro: rodeo dates + opening act'),
    (87,  'Get fans decisions'),
    (88,  'APSL: rodeo-day kickoffs + home dates'),
    (89,  'Liga 1 / women / youth home dates'),
    (90,  'Find the first supporters'),
    (91,  'Fans'' vote'),
    (92,  'Order the scarves'),
    (94,  'BYOB zone rules + fencing'),
    (96,  'Match-day kit'),
    (97,  'Tell everyone the home games'),
    (98,  'Field ready for April'),
    (99,  'Youth walk-out + Autograph Alley'),
    (100, 'First home game dress rehearsal'),
    (101, 'Head counts + first money report'),
    (102, 'Raffle / 50/50 licence'),
    (103, 'Theme days + festival day'),
    (104, '🎟 Tickets for home games'),
    (105, 'Neighbourhood partners'),
    (106, 'Season preview to press'),
    (107, 'Kids'' zone + half-time challenge'),
    (108, 'Board: club liquor license'),
    (109, 'Peer clubs: attorney + bylaws'),
    (112, 'Barn food vending issue'),
    (114, 'Gate 1: attorney confirms'),
    (115, 'Amend bylaws'),
    (116, 'City: zoning / CO for the Barn'),
    (117, 'City: food license + taxes'),
    (118, 'Meet neighbours + councilmember'),
    (119, 'File the club license (C)'),
    (120, 'Phase 5: RAMP, bar manager'),
    (121, 'Open 2027 supporter memberships'),
    (122, 'Price match-day extras'),
    (123, 'City: music / event permit'),
    (124, 'Mark APSL home games'),
    (125, 'Big games: band, tickets, sponsors'),
    (126, 'Mark the BYOB zone on the planner'),
    (127, 'Barn after big games'),
    (128, 'TVs: commercial account?'),
    (129, 'Approve the supporters'' ad'),
    (130, 'Supporters'' sign-up funnel'),
    (131, 'Switch on the supporters'' ad?'),
    (132, 'First supporters'' meet-up'),
    (133, 'Supporters'' first election'),
    (134, 'Start the supporters'' group'),
    (135, 'ED + board: who holds the license'),
    (136, 'Attorney: membership model'),
    (137, 'Bylaws draft'),
    (138, 'LeagueApps: membership application'),
    (139, 'FH: members list + ballot'),
    (140, 'Quota: buy a club license?'),
    (141, 'Right-to-Know: send request'),
    (142, 'Right-to-Know: answer due')
  ) v(id, title)
 WHERE t.id = v.id AND t.title IS NULL;

COMMIT;
