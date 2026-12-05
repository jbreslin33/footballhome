-- 5422: 📰 paper_download_inventory says where a counted find really stands (5420 called every not-yet-downloaded
-- one "clip coming"): waiting for the phone / phone gave up / cited only / downloaded, clip coming / on the page.
BEGIN;
CREATE OR REPLACE VIEW paper_download_inventory AS
SELECT h.image_id, h.published_on, h.publication, h.page_label, h.place, h.terms, h.verdict, h.verdict_by, h.verdict_reason,
       f.status AS fetch_status, f.priority, f.attempts, f.last_error, f.saved_at, f.clip_on_page_at,
       CASE
         WHEN h.verdict = 'left_out' THEN 'left out (listed at the bottom of the page)'
         WHEN h.verdict = 'unsure' THEN 'couldn''t tell (listed at the bottom of the page)'
         WHEN f.clip_on_page_at IS NOT NULL THEN 'on the page'
         WHEN f.status = 'cited_only' THEN 'on the page, cited only (after 1990)'
         WHEN f.id IS NULL THEN 'not on the download list'
         WHEN f.status = 'failed' THEN 'phone gave up'
         WHEN f.status = 'saved' AND h.verdict = 'ours' THEN 'downloaded — clip coming'
         WHEN f.status = 'saved' THEN 'downloaded — text not checked yet'
         WHEN f.priority > (SELECT fetch_max_priority FROM paper_fetch_policy WHERE id = 1) THEN 'found — waits for the owner (plain "Lighthouse")'
         WHEN h.verdict = 'ours' THEN 'on the page, waiting for the phone to download it'
         ELSE 'found — waiting for the phone to download it'
       END AS state
  FROM paper_search_hits h LEFT JOIN paper_page_fetches f ON f.image_id = h.image_id;
COMMIT;
