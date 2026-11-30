-- 🗂 Projects (James 11/30: "i thought its not proposlas now but plan. a proposal would be like the turf pitch
-- right?" · "yes build it").  A proposal asks for a yes; a project is a yes with a plan and things to do.
-- Same tables and renderer: proposals.kind says which, and a project names its ✅ to-do category so its page
-- shows that checklist (done / open, by month) above the plan.  #projects lists them, #projects/<code> draws one;
-- #proposals keeps only proposals.  Get fans moves over and drops its old code (rodeo-day-crowds → get-fans);
-- its to-dos link to the new page.

BEGIN;

ALTER TABLE proposals ADD COLUMN kind text NOT NULL DEFAULT 'proposal' CHECK (kind IN ('proposal', 'project'));
ALTER TABLE proposals ADD COLUMN todo_category_id integer REFERENCES todo_categories(id) ON DELETE SET NULL;

INSERT INTO proposal_statuses (code, label, icon, sort_order) VALUES
  ('in_progress', 'In progress', '🚧', 5),
  ('done',        'Done',        '🏁', 6)
ON CONFLICT (code) DO NOTHING;

UPDATE proposals SET kind = 'project', code = 'get-fans', icon = '📣', status_code = 'in_progress',
       todo_category_id = (SELECT id FROM todo_categories WHERE name = 'Get fans' ORDER BY id DESC LIMIT 1)
 WHERE code = 'rodeo-day-crowds';

UPDATE person_todos SET link = '#projects/get-fans' WHERE link = '#proposals/rodeo-day-crowds';

INSERT INTO menu_pages (code, group_code, label, icon, audience, sort_order, screens)
VALUES ('projects', 'club', 'Projects', '🗂', 'admin', 2, '{projects}');

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public, is_active) VALUES
 ('System', 'Projects — none yet',        'proposals', 'projects_empty',   'No projects yet.', 40, true, false, true),
 ('System', 'Projects — missing',         'proposals', 'projects_missing', 'That project is not here any more.', 41, true, false, true),
 ('System', 'Projects — checklist head',  'proposals', 'checklist',        'To do', 42, true, false, true),
 ('System', 'Projects — progress',        'proposals', 'progress',         '{done} of {total} done', 43, true, false, true),
 ('System', 'Projects — due',             'proposals', 'due',              'due {when}', 44, true, false, true),
 ('System', 'Projects — no date',         'proposals', 'no_date',          'No date', 45, true, false, true),
 ('System', 'Projects — tick',            'proposals', 'tick',             '✓ Done', 46, true, false, true),
 ('System', 'Projects — untick',          'proposals', 'untick',           '↩ Undo', 47, true, false, true),
 ('System', 'Projects — overdue',         'proposals', 'overdue',          'overdue', 48, true, false, true),
 ('System', 'Projects — plan head',       'proposals', 'plan',             'The plan', 49, true, false, true)
ON CONFLICT DO NOTHING;

COMMIT;
