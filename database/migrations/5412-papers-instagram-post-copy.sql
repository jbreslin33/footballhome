-- 5412: 📸 Post a Lighthouse in the Papers find to Instagram — the words on the card and the caption.
-- Owner 12/05: "can we also work on a button on each one to post to instagram. but it would show a preview first
-- of exactly what it would look like?" · "same as we do for games etc".  The exhibit page (admins only) draws the
-- 1080×1350 card from the clip, shows it with the caption, and publishes those exact bytes through
-- /api/social/content.  Placeholders: {date} {paper} {page} {place} {year}.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order)
SELECT 'System', 'Lighthouse in the Papers — Instagram card heading', 'papers_post', 'card', NULL,
       'LIGHTHOUSE IN THE PAPERS', 0
 WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'papers_post' AND tier = 'card');
INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order)
SELECT 'System', 'Lighthouse in the Papers — Instagram caption', 'papers_post', 'caption', NULL,
       E'📰 Lighthouse in the Papers\n{date} — {paper}, page {page} ({place})\n\nFrom the archive: Lighthouse of Kensington, playing since 1893.\n\n#LighthouseSoccer #Kensington #Philadelphia #SoccerHistory #OnThisDay',
       1
 WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'papers_post' AND tier = 'caption');
COMMIT;
