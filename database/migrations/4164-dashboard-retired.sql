-- 4164 — #dashboard retired (owner 12/01: "i don't even use the dashbaord
-- lol" · "yes retire it").  The tile leaves the menu and its wording is
-- switched off (kept, not deleted); old #dashboard links land on the
-- Calendar (navigation.js RETIRED).  Screen + /api/dashboard deleted.
UPDATE menu_pages SET is_active = false WHERE code = 'dashboard';
UPDATE message_templates SET is_active = false, updated_at = now() WHERE kind = 'dashboard';
