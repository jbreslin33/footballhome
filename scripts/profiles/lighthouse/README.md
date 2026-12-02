# Lighthouse in the Papers — research kit (migration 5233)

- `clips.tsv` — the manifest the migration was generated from (date, paper, page, source, source id, headline, summary, clip file).
- `gen_migration.py` — wrote `database/migrations/5233-lighthouse-in-the-papers.sql` from `clips.tsv`. For NEW clippings write a
  new numbered migration that INSERTs into `profile_clippings` (the 5233 inserts are ON CONFLICT DO NOTHING).
- `addclip.py` — appends a row + copies the latest Claude-in-Chrome zoom capture into `frontend/exhibit/lighthouse-papers-clips/`.
- `loc_page.py LCCN DATE SEQ OUT` — Library of Congress (Chronicling America) ALTO text + IIIF base for a page; ALTO units are
  4× the IIIF pixel grid on the Evening Public Ledger (sn83045211), so divide block coords by 4 to crop.

Newspapers.com is read in the owner's signed-in Chrome (viewer + zoom capture). Throttle: background fetch of /newspage/ pages
hit 429s and a Cloudflare check — read pages one at a time. Post-1990 articles are cited without an image (copyright).
