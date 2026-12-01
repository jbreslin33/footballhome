-- 5218 — 🗻 The pyramid page's words for every country (owner 12/01: "apsl pyramid should just be apsl. mls just mls. then
-- there can be a usa soccer pyramid (all affiliated leagues)" · "pick country then it would show thier pyradmid" · "ncaa
-- is not affiliated with us soccer"). Kind apsl_pyramid (the page's copy, MessageCopy.block).
BEGIN;
UPDATE message_templates SET body = 'USA soccer pyramid' WHERE kind = 'apsl_pyramid' AND tier = 'title';
UPDATE message_templates SET body = '{league} · {clubs} clubs · {teams} teams · {levels} levels' WHERE kind = 'apsl_pyramid' AND tier = 'shape_side_header';

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'APSL pyramid', v.label, 'apsl_pyramid', v.tier, v.body, true, v.sort_order
  FROM (VALUES
    ('Pyramid — country picker button', 'world_pick', '🌍 {country} ▾', 500),
    ('Pyramid — country picker search box', 'world_search', 'Type a country…', 501),
    ('Pyramid — the USA''s own pyramid in the picker', 'world_usa', 'USA soccer pyramid', 502),
    ('Pyramid — another country''s page title', 'world_title', '{country}', 503),
    ('Pyramid — a pyramid not under the country''s federation (NCAA)', 'world_unaffiliated', 'Not under US Soccer', 504),
    ('Pyramid — totals line, another country', 'world_totals', '{leagues} leagues · {tiers} levels', 505),
    ('Pyramid — men pill', 'world_men', 'Men', 506),
    ('Pyramid — women pill', 'world_women', 'Women', 507),
    ('Pyramid — a level''s label', 'world_level', 'Level {n}', 508),
    ('Pyramid — a league''s team count', 'world_teams', '{n} teams', 509),
    ('Pyramid — where the leagues come from', 'world_source', 'Leagues from Wikipedia, read {date}.', 510),
    ('Pyramid — no leagues known yet', 'world_empty', 'No leagues for {country} yet.', 511),
    ('Pyramid — loading another country', 'world_loading', 'Loading {country}…', 512)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = v.tier);
COMMIT;
