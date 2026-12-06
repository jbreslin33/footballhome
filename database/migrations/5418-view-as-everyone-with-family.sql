-- 5418 (2026-12-06) — 🎭 view-as works for EVERY person, and the picker
-- shows who belongs to whom.
--
-- Owner 12/06, after "This person has never signed in … view as their
-- parent instead" on a 16-year-old just moved to Liga 1: "then we need a
-- view for all but parents should have kids in parens and vice versa on
-- the view as drop down".
--
-- View-as borrows the viewed person's own login row (core/ViewAs).  Someone
-- who never signed in has none, so one is made for them the first time an
-- admin views as them — marked users.view_as_only so it never counts as
-- "has claimed a login":
--   • Google sign-in's name match (OAuthController, audit 2026-08-30) still
--     adopts the person and takes the row over instead of making a second,
--     split person;
--   • a magic-link sign-in takes the row over too.
-- Either real sign-in clears the mark.  The last-seen heartbeat already
-- skips view-as requests, so "never signed in" on the boards stays true.
--
-- The picker (👤 Account) gets a 👪 Parents group — "Laura Foster (Howard
-- Sherman III)" — and each kid carries their parents — "Howard Sherman III
-- (Laura Foster)" — from person_guardians via GET /api/admin/families.

ALTER TABLE users ADD COLUMN IF NOT EXISTS view_as_only BOOLEAN NOT NULL DEFAULT false;
COMMENT ON COLUMN users.view_as_only IS
  'mig 5418: row made only so an admin can view as this person; they have never signed in. Cleared by their first real sign-in.';

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Account', v.label, 'view_as', v.tier, NULL, v.body, v.sort_order, true, true, false
  FROM (VALUES
    ('View-as picker — the parents group', 'parents_group', '👪 Parents', 10)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'view_as' AND m.tier = v.tier);
