-- 5386: FH Assistant 1.10 — the 📰 step script is re-run every 10 s on the page (1.9 ran it once, on the first
-- page-load event; the first real page, 12/05 9:13, timed out with no word from it — likely a Cloudflare check
-- page that reloaded under it).  A timeout now reports the page's title/address.  The page that 1.9 burned an
-- attempt on gets it back.
BEGIN;
INSERT INTO phone_app_releases (version_code, version_name, apk_url, notes)
SELECT 11, '1.10', (SELECT apk_url FROM phone_app_releases ORDER BY version_code DESC LIMIT 1),
       'FH Assistant: 📰 newspaper pages keep trying the page instead of giving up after one look'
 WHERE NOT EXISTS (SELECT 1 FROM phone_app_releases WHERE version_code = 11);
UPDATE paper_page_fetches SET attempts = 0, last_error = NULL, status = 'queued'
 WHERE last_error LIKE 'no answer in % s' AND saved_at IS NULL;
COMMIT;
