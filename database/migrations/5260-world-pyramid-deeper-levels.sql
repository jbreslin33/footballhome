-- 5260 — 🗻 Deeper levels for every country's pyramid (to do 143, "we want to try to get all countries domestic league
-- pyramdids"). The first source (Wikipedia's competitions list) stops at 1–3 levels for most countries; each country's
-- own "<X> football league system" article goes further (England to level 20, Ireland 15, India 11 …).
-- scripts/pyramid-world/deepen.py reads those articles and, where one goes deeper, replaces those levels with its
-- leagues; world_pyramid_leagues.source_url = the article a row came from (NULL = the pyramid's own source).
BEGIN;
ALTER TABLE world_pyramid_leagues ADD COLUMN IF NOT EXISTS source_url text;

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'APSL pyramid', v.label, 'apsl_pyramid', v.tier, v.body, true, v.sort_order
  FROM (VALUES
    ('Pyramid — the articles the deeper levels come from', 'world_source_also', 'More levels from {articles}.', 513)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = v.tier);
COMMIT;

-- to do 143: note what's done
UPDATE person_todos
   SET body = body || E'\n- Done 12/02: lower levels from each country''s own Wikipedia league-system article (63 pyramids deeper: England 20 levels, Ireland 15, New Zealand 15, India 11 …).'
 WHERE id = 143 AND person_id = 1 AND done_at IS NULL AND body NOT LIKE '%Done 12/02: lower levels%';
