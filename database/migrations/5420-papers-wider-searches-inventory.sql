-- 5420: 📰 Lighthouse in the Papers — search Newspapers.com again, wider, from FH Assistant; one inventory of every
-- page found, downloaded and checked; the finds left out listed for the owner.
-- Owner 12/05: "i think your missing stuff" (only ever one search: the exact phrase "Lighthouse Boys", nationwide, to
-- 1977) · "also just lighthouse can be used and we can cull it out after right?" · "based on surronding text" ·
-- "yes build it" · "we need an inventory of what needs to downloadd nad track it!" · "at bottom of page should be links
-- to all Lighthouse stuff you left out because you thout it was not the club … so i can go thrgugh them and you can go
-- through again later".
--   paper_search_terms   what to search for (fetch_priority = which pages the phone downloads first)
--   paper_searches       one row per term × state (PA/NJ/DE) × date range; a range with more than search_split_over
--                        hits is cut in half by the server (status 'split') until each piece can be listed whole
--   paper_search_hits    every Newspapers.com page any search found = THE inventory; verdict ours / left_out / unsure
--                        (check_text.py reads the newsprint around each hit with Tesseract after the page lands)
--   paper_page_fetches   + priority (+ mention_id may be empty: a page is downloaded before we know it is ours)
-- Views: paper_download_inventory (one line per page, its state) · paper_search_progress (per term).
BEGIN;

CREATE TABLE paper_search_terms (
  id serial PRIMARY KEY,
  keyword text NOT NULL UNIQUE,              -- as typed in Newspapers.com's search box
  label text NOT NULL,
  fetch_priority int NOT NULL,               -- lower = its pages are downloaded first
  is_on boolean NOT NULL DEFAULT true,
  sort_order int NOT NULL DEFAULT 0
);
INSERT INTO paper_search_terms (keyword, label, fetch_priority, sort_order) VALUES
  ('"Lighthouse Boys"', 'Lighthouse Boys', 10, 1),
  ('"Light House Boys"', 'Light House Boys', 10, 2),
  ('"Lighthouse" soccer', 'Lighthouse + soccer', 20, 3),
  ('"Light House" soccer', 'Light House + soccer', 20, 4),
  ('"Lighthouse" Kensington', 'Lighthouse + Kensington', 25, 5),
  ('"Light House" Kensington', 'Light House + Kensington', 25, 6),
  ('"Lighthouse" football', 'Lighthouse + football', 30, 7),
  ('"Light House" football', 'Light House + football', 30, 8),
  ('"Lighthouse Club"', 'Lighthouse Club', 40, 9),
  ('"Lighthouse Settlement"', 'Lighthouse Settlement', 40, 10),
  ('"Lighthouse Girls"', 'Lighthouse Girls', 40, 11),
  ('Lighthouse', 'Lighthouse (any)', 90, 12),
  ('"Light House"', 'Light House (any)', 95, 13);

CREATE TABLE paper_searches (
  id serial PRIMARY KEY,
  term_id int NOT NULL REFERENCES paper_search_terms(id) ON DELETE CASCADE,
  location text NOT NULL,                    -- Newspapers.com location filter: us-pa, us-nj, us-de
  date_start date NOT NULL,
  date_end date NOT NULL,
  parent_id int REFERENCES paper_searches(id) ON DELETE CASCADE,
  status text NOT NULL DEFAULT 'queued' CHECK (status IN ('queued', 'done', 'split', 'failed')),
  total int,                                 -- "N matches" as Newspapers.com counted them
  harvested int,                             -- hits read off the list
  new_hits int,                              -- of those, pages no earlier search had found
  attempts int NOT NULL DEFAULT 0,
  claimed_at timestamptz,
  claimed_device_id int REFERENCES phone_relay_devices(id) ON DELETE SET NULL,
  last_error text,
  done_at timestamptz,
  created_at timestamptz NOT NULL DEFAULT now(),
  UNIQUE (term_id, location, date_start, date_end)
);
CREATE INDEX paper_searches_queued_idx ON paper_searches (status) WHERE status = 'queued';
-- every term × state × decade, 1880 → today
INSERT INTO paper_searches (term_id, location, date_start, date_end)
SELECT t.id, loc, make_date(d, 1, 1), LEAST(make_date(d + 9, 12, 31), make_date(2026, 12, 31))
  FROM paper_search_terms t, unnest(ARRAY['us-pa', 'us-nj', 'us-de']) loc, generate_series(1880, 2020, 10) d;

CREATE TABLE paper_search_hits (
  image_id text PRIMARY KEY CHECK (image_id ~ '^[0-9]+$'),
  published_on date,
  publication text NOT NULL DEFAULT '',
  page_label text NOT NULL DEFAULT '',
  place text NOT NULL DEFAULT '',
  hits int,
  terms text[] NOT NULL DEFAULT '{}',       -- every keyword that found this page
  first_search_id int REFERENCES paper_searches(id) ON DELETE SET NULL,
  found_at timestamptz NOT NULL DEFAULT now(),
  verdict text CHECK (verdict IN ('ours', 'left_out', 'unsure')),
  verdict_by text,                           -- text (Tesseract + relevance.py) · place (12/02 rule) · rule · owner
  verdict_reason text,
  verdict_at timestamptz,
  snippet text                               -- the newsprint read around "Lighthouse"
);
CREATE INDEX paper_search_hits_verdict_idx ON paper_search_hits (verdict);

-- What is already on the page counts as ours (the 12/02 rule: "Lighthouse Boys" in a Philadelphia-area paper).
-- The owner will go through those later too.
INSERT INTO paper_search_hits (image_id, published_on, publication, page_label, place, hits, terms, verdict, verdict_by, verdict_reason, verdict_at)
SELECT DISTINCT ON (m.source_ref) m.source_ref, m.published_on, pub.name, m.page_label, m.place, m.hits, ARRAY['"Lighthouse Boys"'],
       'ours', 'place', '"Lighthouse Boys" in a Philadelphia-area paper (12/02 rule — not text-checked yet)', now()
  FROM profile_mentions m JOIN publications pub ON pub.id = m.publication_id
 WHERE m.source = 'newspapers.com' AND m.source_ref ~ '^[0-9]+$'
 ORDER BY m.source_ref, m.id;

ALTER TABLE paper_page_fetches ALTER COLUMN mention_id DROP NOT NULL;
ALTER TABLE paper_page_fetches ADD COLUMN priority int NOT NULL DEFAULT 100;
UPDATE paper_page_fetches SET priority = 10;       -- the "Lighthouse Boys" pages already on the list

ALTER TABLE paper_fetch_policy
  ADD COLUMN search_url_template text,
  ADD COLUMN search_script text,
  ADD COLUMN search_gap_seconds int NOT NULL DEFAULT 20,
  ADD COLUMN search_timeout_seconds int NOT NULL DEFAULT 900,
  ADD COLUMN search_split_over int NOT NULL DEFAULT 900,
  ADD COLUMN fetch_until_year int NOT NULL DEFAULT 1990,        -- later pages: listed, not downloaded (copyright)
  ADD COLUMN fetch_max_priority int NOT NULL DEFAULT 50,        -- count first: plain "Lighthouse" pages (90+) wait for the owner
  ADD COLUMN next_kind text NOT NULL DEFAULT 'search';          -- the phone alternates a search and a page
UPDATE paper_fetch_policy SET
  search_url_template = 'https://www.newspapers.com/search/results/?keyword={keyword}&date-start={start}&date-end={end}&location={location}',
  search_script = $SS$// 📰 FH Assistant's step for ONE Newspapers.com SEARCH (mig 5413) — copy of record; the live copy is
// paper_fetch_policy.search_script (change it by migration, no app update).  Same reading as the 12/02 Chrome harvest
// (window.fhH): the "N matches" count, then "Show more results" until every hit is listed; each hit card gives the image
// id, "Paper • Page N", the date and the place.  The server fills __ID__ (search id) and __SPLIT__ (a count above
// which the search is too big: report the count only and the server cuts the dates in half).
// FH bridge: event(id, kind, text) kinds: results ({total, split?, results:[{id,paper,date,place,hits}]}) | fail | signin
(async function (ID, SPLIT) {
  if (window.__fhStep === ID) return;
  window.__fhStep = ID;
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const say = (k, v) => FH.event(ID, k, typeof v === 'string' ? v : JSON.stringify(v));
  const cards = () => document.querySelectorAll('[role="group"] a[href*="/image/"]').length;
  const collect = () => {
    const out = [], seen = new Set();
    document.querySelectorAll('[role="group"]').forEach(g => {
      const a = g.querySelector('a[href*="/image/"]'); if (!a) return;
      const id = (a.getAttribute('href').match(/image\/(\d+)/) || [])[1];
      if (!id || seen.has(id)) return; seen.add(id);
      const L = g.innerText.split('\n').map(s => s.trim()).filter(Boolean);
      const m = (L.find(s => /of \d+ match/.test(s)) || '').match(/of (\d+)/);
      out.push({ id, paper: L[0] || '', date: L[1] || '', place: L[2] || '', hits: m ? +m[1] : null });
    });
    return out;
  };
  let total = null;
  for (let t = 0; t < 40; t++) {
    await sleep(1500);
    if (/\/signin|\/login/.test(location.pathname)) { say('signin', 'Newspapers.com wants you signed in'); return; }
    const txt = document.body ? document.body.innerText : '';
    const m = txt.match(/([\d,]+)\s+match(es)?\b/i);
    if (m && (cards() > 0 || +m[1].replace(/,/g, '') === 0)) { total = +m[1].replace(/,/g, ''); break; }
    if (/\bno (results|matches)\b/i.test(txt) && t > 3) { total = 0; break; }
  }
  if (total === null) { say('fail', 'the search results never loaded'); return; }
  if (total > SPLIT) { say('results', { total, split: true, results: [] }); return; }
  let stalls = 0;
  while (cards() < total) {
    const b = [...document.querySelectorAll('button')].find(b => /Show more results/i.test(b.textContent));
    if (!b) break;
    const before = cards();
    b.click();
    await sleep(3500);
    if (cards() <= before) {
      if (++stalls > 4) break;
      await sleep(20000);           // Newspapers.com slows down a busy reader: wait, then try again
    } else stalls = 0;
  }
  say('results', { total, results: collect() });
})('__ID__', __SPLIT__);
$SS$
 WHERE id = 1;

-- One line per Newspapers.com page we know of: where it stands.
CREATE VIEW paper_download_inventory AS
SELECT h.image_id, h.published_on, h.publication, h.page_label, h.place, h.terms, h.verdict, h.verdict_by, h.verdict_reason,
       f.status AS fetch_status, f.priority, f.attempts, f.last_error, f.saved_at, f.clip_on_page_at,
       CASE
         WHEN h.verdict = 'ours' AND f.clip_on_page_at IS NOT NULL THEN 'on the page'
         WHEN h.verdict = 'ours' THEN 'ours — clip coming'
         WHEN h.verdict = 'left_out' THEN 'left out (listed at the bottom of the page)'
         WHEN h.verdict = 'unsure' THEN 'couldn''t tell (listed at the bottom of the page)'
         WHEN f.id IS NULL THEN 'not on the download list'
         WHEN f.status = 'failed' THEN 'phone gave up'
         WHEN f.status = 'saved' THEN 'downloaded — text not checked yet'
         WHEN f.priority > (SELECT fetch_max_priority FROM paper_fetch_policy WHERE id = 1) THEN 'found — waits for the owner (plain "Lighthouse")'
         ELSE 'waiting for the phone'
       END AS state
  FROM paper_search_hits h LEFT JOIN paper_page_fetches f ON f.image_id = h.image_id;

CREATE VIEW paper_search_progress AS
SELECT t.sort_order, t.keyword, t.fetch_priority,
       count(*) FILTER (WHERE s.status = 'queued') AS searches_waiting,
       count(*) FILTER (WHERE s.status = 'done') AS searches_done,
       count(*) FILTER (WHERE s.status = 'split') AS searches_split,
       count(*) FILTER (WHERE s.status = 'failed') AS searches_failed,
       COALESCE(sum(s.harvested) FILTER (WHERE s.status = 'done'), 0) AS hits_listed,
       COALESCE(sum(s.new_hits) FILTER (WHERE s.status = 'done'), 0) AS new_pages
  FROM paper_search_terms t LEFT JOIN paper_searches s ON s.term_id = t.id
 GROUP BY t.id ORDER BY t.sort_order;

INSERT INTO phone_app_releases (version_code, version_name, apk_url, notes)
SELECT 12, '1.11', (SELECT apk_url FROM phone_app_releases ORDER BY version_code DESC LIMIT 1),
       'FH Assistant: 📰 newspaper pages also run the Newspapers.com searches (Lighthouse, Light House …) between pages'
 WHERE NOT EXISTS (SELECT 1 FROM phone_app_releases WHERE version_code = 12);

COMMIT;
