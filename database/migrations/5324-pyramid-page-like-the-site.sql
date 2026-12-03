-- 5324 (2026-12-03) — 🗻 #pyramid works like the rest of the site (owner: "the pyramind page should work like rest of site.
-- and be properly navigatable. but also allow for non login public link. one that can take you to just one pyramid or all"
-- · "right now its separaete and that is prob my fault"). The site's top bar stays on the page (11/24's bar-less display page
-- undone; ⛶ in ☰ is the full screen), every pyramid picked is its own history entry (Back walks them), so ☰'s
-- "← Football Home" is retired. On one league of the USA's pyramid ☰ also copies the whole pyramid's public link
-- (#pyramid/all, or #pyramid/women); "🔗 Copy link" stays this pyramid's (#pyramid/<league> or #pyramid/<country>).
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public)
SELECT 'APSL pyramid', 'APSL pyramid — copy the whole pyramid''s link (on one league)', 'apsl_pyramid', 'link_copy_all', '🔗 Copy link · whole pyramid', 40, true, true
WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = 'link_copy_all');
UPDATE message_templates SET body = '🔗 Copy link · this pyramid', updated_at = now()
WHERE kind = 'apsl_pyramid' AND tier = 'link_copy';
UPDATE message_templates SET is_active = false, updated_at = now()
WHERE kind = 'apsl_pyramid' AND tier = 'menu_site';
COMMIT;
