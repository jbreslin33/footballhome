-- 5399: 📰 Lighthouse in the Papers inventory — every Newspapers.com find has one paper_page_fetches row and the
-- DB knows whether its clip is actually on the page.  Owner 12/05: "did we miss any … we need an inventory system
-- right? a check that all the found items are actually on page right?" · "and in db etc".
--
-- scripts/profiles/lighthouse/inventory.py runs after every crop (papers-crop.service): stamps clip_on_page_at
-- for each find whose crop is in the page's index, clears it when not; a 'saved' page with no clip after 15 min
-- goes back to the queue; a newly loaded mention gets its row.  paper_inventory = one line per find.
-- First run 12/05: 449 on the page, 1,916 waiting, 2 cited only (1994/1997), nothing missing.
BEGIN;

ALTER TABLE paper_page_fetches DROP CONSTRAINT paper_page_fetches_status_check;
ALTER TABLE paper_page_fetches ADD CONSTRAINT paper_page_fetches_status_check
    CHECK (status IN ('queued', 'saved', 'failed', 'cited_only'));
ALTER TABLE paper_page_fetches ADD COLUMN IF NOT EXISTS clip_on_page_at timestamptz;
ALTER TABLE paper_page_fetches ADD COLUMN IF NOT EXISTS inventory_checked_at timestamptz;
ALTER TABLE paper_page_fetches ADD COLUMN IF NOT EXISTS inventory_refetches integer NOT NULL DEFAULT 0;

-- Post-1990 finds are cited without an image (copyright) — still on the inventory.
INSERT INTO paper_page_fetches (mention_id, image_id, status)
SELECT DISTINCT ON (m.source_ref) m.id, m.source_ref, 'cited_only'
  FROM profile_mentions m
 WHERE m.source = 'newspapers.com' AND m.year > 1990
 ORDER BY m.source_ref, m.id
ON CONFLICT DO NOTHING;

CREATE OR REPLACE VIEW paper_inventory AS
SELECT m.id AS mention_id, m.profile_id, f.image_id, m.published_on, pub.name AS paper, m.page_label,
       CASE WHEN f.id IS NULL                 THEN 'MISSING from the queue'
            WHEN f.clip_on_page_at IS NOT NULL THEN 'on the page'
            WHEN f.status = 'cited_only'       THEN 'cited only (post-1990)'
            WHEN f.status = 'failed'           THEN 'phone gave up'
            WHEN f.status = 'saved'            THEN 'saved, clip not on the page yet'
            ELSE 'waiting for the phone' END AS state,
       f.status, f.attempts, f.inventory_refetches, f.last_error, f.file_name, f.saved_at, f.clip_on_page_at, f.inventory_checked_at
  FROM profile_mentions m
  JOIN publications pub ON pub.id = m.publication_id
  LEFT JOIN paper_page_fetches f ON f.image_id = m.source_ref
 WHERE m.source = 'newspapers.com';

COMMIT;
