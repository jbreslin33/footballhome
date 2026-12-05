#!/usr/bin/env python3
"""📰 Lighthouse in the Papers inventory (mig 5399): is every Newspapers.com find's clip actually on the page?

Runs after crop_pages.py in papers-crop.service (every page that lands + the 10-min backstop).  Owner 12/05:
"did we miss any … we need an inventory system right? a check that all the found items are actually on page".

  * clip_on_page_at = when the find's crop is in pages/index.json AND its file exists (cleared if it goes away)
  * a 'saved' page with no clip 15 min after saving goes back to the queue (the phone fetches it again)
  * a Newspapers.com mention with no paper_page_fetches row gets one (queued ≤1990, cited_only after)
Prints one summary line (the journal keeps it).  Full list: SELECT * FROM paper_inventory.
usage: inventory.py
"""
import glob, json, os, subprocess, sys

ROOT = '/srv/footballhome'
PAGES = f'{ROOT}/frontend/exhibit/lighthouse-papers-clips/pages'
PSQL = ['sudo', '-n', 'podman', 'exec', '-i', 'footballhome_db', 'psql', '-U', 'footballhome_user',
        '-d', 'footballhome', '-XAtq', '-v', 'ON_ERROR_STOP=1']

try:
    indexed = set(json.load(open(f'{PAGES}/index.json')))
except (OSError, ValueError):
    sys.exit('inventory: no pages/index.json yet')
on_page = sorted(i for i in indexed if i.isdigit() and os.path.exists(f'{PAGES}/{i}.jpg'))
ids = ','.join(f"('{i}')" for i in on_page) or "('')"

sql = f"""
BEGIN;
CREATE TEMP TABLE clips (image_id text PRIMARY KEY) ON COMMIT DROP;
INSERT INTO clips VALUES {ids};
INSERT INTO paper_page_fetches (mention_id, image_id, status)
SELECT DISTINCT ON (m.source_ref) m.id, m.source_ref, CASE WHEN m.year > 1990 THEN 'cited_only' ELSE 'queued' END
  FROM profile_mentions m
 WHERE m.source = 'newspapers.com' AND m.source_ref ~ '^[0-9]+$'
   AND NOT EXISTS (SELECT 1 FROM paper_page_fetches f WHERE f.image_id = m.source_ref)
 ORDER BY m.source_ref, m.id;
UPDATE paper_page_fetches f SET clip_on_page_at = COALESCE(f.clip_on_page_at, now())
 WHERE f.image_id IN (SELECT image_id FROM clips) AND f.clip_on_page_at IS NULL;
UPDATE paper_page_fetches f SET clip_on_page_at = NULL
 WHERE f.clip_on_page_at IS NOT NULL AND f.image_id NOT IN (SELECT image_id FROM clips);
-- already re-fetched once for this and still no clip (e.g. no highlight boxes to crop around): stop, say why
UPDATE paper_page_fetches f SET status = 'failed',
       last_error = 'inventory: fetched twice and still no clip on the page (no Lighthouse highlight boxes to cut around?)'
 WHERE f.status = 'saved' AND f.clip_on_page_at IS NULL AND f.inventory_refetches >= 1
   AND (f.saved_at IS NULL OR f.saved_at < now() - interval '15 minutes');
UPDATE paper_page_fetches f SET status = 'queued', attempts = 0, claimed_at = NULL, inventory_refetches = f.inventory_refetches + 1,
       last_error = 'inventory: saved ' || to_char(f.saved_at AT TIME ZONE 'America/New_York', 'MM/DD HH24:MI') || ' but no clip on the page — fetching again'
 WHERE f.status = 'saved' AND f.clip_on_page_at IS NULL
   AND (f.saved_at IS NULL OR f.saved_at < now() - interval '15 minutes');
UPDATE paper_page_fetches SET inventory_checked_at = now();
SELECT string_agg(state || ' ' || n, ' · ' ORDER BY n DESC)
  FROM (SELECT state, count(*) n FROM paper_inventory GROUP BY state) s;
COMMIT;
"""
r = subprocess.run(PSQL, input=sql, capture_output=True, text=True)
if r.returncode:
    sys.exit('inventory: ' + r.stderr.strip())
print('inventory: ' + r.stdout.strip())
