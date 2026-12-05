-- 5413: 🎗️ Fundraising — a top-level menu group with one page, #fundraising.
-- Owner 12/05: "we need a fundraising page. under new fundraising pill at top
-- level? add projects there. Golf outing at juniata, 5k race at lh, 4x year
-- sports/programming banquet. monetize home soccer games." · "all sep projects"
-- · "also add in 'LightHouse Party' it will be a dj type event".
--
-- Each fundraiser is its own project (fundraising_projects).  A project
-- carries a status (fundraising_statuses), where / how often / next date, a
-- goal, notes, and lines (fundraising_items): to-dos, money in, money out.
-- A ticked money line is money actually in (or paid); unticked = expected.
BEGIN;

CREATE TABLE IF NOT EXISTS fundraising_statuses (
  code       text PRIMARY KEY,
  label      text NOT NULL,
  icon       text NOT NULL,
  sort_order integer NOT NULL
);
INSERT INTO fundraising_statuses (code, label, icon, sort_order) VALUES
  ('idea',     'Idea',     '💡', 1),
  ('planning', 'Planning', '📝', 2),
  ('on',       'On',       '🟢', 3),
  ('done',     'Done',     '✅', 4)
ON CONFLICT (code) DO NOTHING;

CREATE TABLE IF NOT EXISTS fundraising_projects (
  id          bigserial PRIMARY KEY,
  name        text NOT NULL,
  icon        text NOT NULL DEFAULT '🎗️',
  summary     text,
  venue       text,
  cadence     text,
  status_code text NOT NULL DEFAULT 'idea' REFERENCES fundraising_statuses(code),
  goal_cents  integer CHECK (goal_cents IS NULL OR goal_cents >= 0),
  next_date   date,
  notes       text,
  sort_order  integer NOT NULL DEFAULT 0,
  created_at  timestamptz NOT NULL DEFAULT now(),
  archived_at timestamptz
);

CREATE TABLE IF NOT EXISTS fundraising_items (
  id           bigserial PRIMARY KEY,
  project_id   bigint NOT NULL REFERENCES fundraising_projects(id) ON DELETE CASCADE,
  kind         text NOT NULL CHECK (kind IN ('todo', 'income', 'cost')),
  label        text NOT NULL,
  amount_cents integer CHECK (amount_cents IS NULL OR amount_cents >= 0),
  done_at      timestamptz,
  created_at   timestamptz NOT NULL DEFAULT now(),
  created_by_person_id bigint REFERENCES persons(id) ON DELETE SET NULL
);
CREATE INDEX IF NOT EXISTS fundraising_items_project_idx ON fundraising_items (project_id, kind, id);

-- The five projects the owner named.
INSERT INTO fundraising_projects (name, icon, summary, venue, cadence, sort_order)
SELECT v.name, v.icon, v.summary, v.venue, v.cadence, v.sort_order
  FROM (VALUES
    ('Golf Outing',                  '⛳', 'Golf outing',                              'Juniata', NULL,          1),
    ('5K Race',                      '🏃', '5K race',                                  'Lighthouse', NULL,       2),
    ('Sports & Programming Banquet', '🍽️', 'Sports / programming banquet',             NULL, '4 times a year',   3),
    ('Home Soccer Games',            '🎟️', 'Monetize home soccer games',               'Lighthouse', NULL,       4),
    ('LightHouse Party',             '🎧', 'DJ event',                                 NULL, NULL,               5)
  ) AS v(name, icon, summary, venue, cadence, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM fundraising_projects p WHERE p.name = v.name);

-- Menu: a new top-level group right after 💰 Money.
UPDATE menu_groups SET sort_order = sort_order + 1
 WHERE sort_order > (SELECT sort_order FROM menu_groups WHERE code = 'money')
   AND NOT EXISTS (SELECT 1 FROM menu_groups WHERE code = 'fundraising');
INSERT INTO menu_groups (code, label, icon, sort_order)
SELECT 'fundraising', 'Fundraising', '🎗️', (SELECT sort_order + 1 FROM menu_groups WHERE code = 'money')
 WHERE NOT EXISTS (SELECT 1 FROM menu_groups WHERE code = 'fundraising');
INSERT INTO menu_pages (code, group_code, label, icon, audience, sort_order, screens)
VALUES ('fundraising', 'fundraising', 'Projects', '🎗️', 'admin', 1, '{fundraising}')
ON CONFLICT (code) DO NOTHING;

-- The page's words.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'Fundraising', v.label, 'fundraising', v.tier, v.body, v.sort_order, true, false
  FROM (VALUES
    ('Page — all-projects pill',                 'all',          'All projects',                 1540),
    ('Page — add a project',                     'add_project',  '＋ Project',                    1541),
    ('Page — new project name prompt',           'new_name',     'Name of the new project',      1542),
    ('Project — where',                          'venue',        'Where',                        1543),
    ('Project — how often',                      'cadence',      'How often',                    1544),
    ('Project — next date',                      'next_date',    'Next date',                    1545),
    ('Project — goal',                           'goal',         'Goal $',                       1546),
    ('Project — notes',                          'notes',        'Notes',                        1547),
    ('Project — to-do section',                  'todo',         '☑️ To do',                      1548),
    ('Project — money in section',               'income',       '💵 Money in',                   1549),
    ('Project — money out section',              'cost',         '💸 Money out',                  1550),
    ('Project — add a line placeholder',         'add_line',     'Add a line…',                  1551),
    ('Project — amount placeholder',             'amount',       '$',                            1552),
    ('Project — money so far ({net} {goal})',    'so_far',       'Net so far {net}',             1553),
    ('Project — money expected ({net})',         'expected',     'expected {net}',               1554),
    ('Project — goal chip ({goal})',             'goal_chip',    'goal {goal}',                  1555),
    ('Project — to-dos done ({done} {total})',   'todo_count',   '{done} of {total} done',       1556),
    ('Project — archive button',                 'archive',      'Archive project',              1557),
    ('Project — archive confirm ({name})',       'archive_ask',  'Archive {name}? It leaves this page.', 1558),
    ('Money line — ticked hint',                 'tick_hint',    'Tick a money line once the money is actually in (or paid).', 1559)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'fundraising' AND m.tier = v.tier);

COMMIT;
