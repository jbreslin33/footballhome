# Lighthouse in the Papers — research kit (migration 5233)

- `clips.tsv` — the manifest the migration was generated from (date, paper, page, source, source id, headline, summary, clip file).
- `gen_migration.py` — wrote `database/migrations/5233-lighthouse-in-the-papers.sql` from `clips.tsv`. For NEW clippings write a
  new numbered migration that INSERTs into `profile_clippings` (the 5233 inserts are ON CONFLICT DO NOTHING).
- `addclip.py` — appends a row + copies the latest Claude-in-Chrome zoom capture into `frontend/exhibit/lighthouse-papers-clips/`.
- `loc_page.py LCCN DATE SEQ OUT` — Library of Congress (Chronicling America) ALTO text + IIIF base for a page; ALTO units are
  4× the IIIF pixel grid on the Evening Public Ledger (sn83045211), so divide block coords by 4 to crop.

Newspapers.com is read in the owner's signed-in Chrome (viewer + zoom capture). Throttle: background fetch of /newspage/ pages
hit 429s and a Cloudflare check — read pages one at a time. Post-1990 articles are cited without an image (copyright).

## 📰 From the phone — FH Assistant 1.9 (migration 5385, 12/05)
The queue now lives in the DB (`paper_page_fetches`, one row per Newspapers.com mention ≤1990; `paper_fetch_policy` = pace,
URL template and the step script). FH Assistant → **📰 Newspaper pages** opens each page in the app's own browser (sign in
to Newspapers.com there once), runs `paper_fetch_policy.step_script` (copy of record: `phone_step.js`), and POSTs the JPG to
`/api/paper-pages/device/save`, which writes `archive/newspapers-fullres/lighthouse/<Paper>_<yyyy>_<mm>_<dd>_Page_<n>.jpg`
plus `lh_hits_phone_<image_id>.json` — `crop_pages.py` / `arrived_markers.py` read them unchanged. Fix the clicks by a
migration that updates `step_script` (no app release). Progress: `SELECT status, count(*) FROM paper_page_fetches GROUP BY 1`.
The laptop runner + `laptop-sync.sh` are superseded; don't run both (the laptop's localStorage queue doesn't know the DB's).
Crops happen on their own: `systemd/user/papers-crop.path` (jbreslin user unit, installed by setup-jobs.sh) runs
`crop_pages.py` the moment a page lands, with `papers-crop.timer` as a 10-minute backstop. The exhibit page shows
every find in date order and picks up each new clip from `pages/index.json`. Check: `systemctl --user status papers-crop.path`.

**Inventory (mig 5399):** every Newspapers.com find has a `paper_page_fetches` row; `inventory.py` (after each crop
run) stamps `clip_on_page_at`, re-queues a saved page with no clip (once; a second miss = failed with the reason)
and queues any newly loaded mention. One line per find: `SELECT state, count(*) FROM paper_inventory GROUP BY 1`.
