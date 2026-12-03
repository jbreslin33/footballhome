-- 🥁 Supporters press-release poster (mig 5311): "Lighthouse was never tied to one nationality or one church. It
-- belongs to the people of Philadelphia." before the handoff (James 12/03 "Lh is not tied to an ethnic group or
-- religion it its tied the people of philadelphia?" · "its beholden to the people of phildaleh?").  "Belongs to"
-- over "beholden to" so it sets up "You belong here."  Card regenerated, type a size down to fit.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Now it''s your turn. You belong here.',
  'Lighthouse was never tied to one nationality or one church. It belongs to the people of Philadelphia. Now it''s your turn. You belong here.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
