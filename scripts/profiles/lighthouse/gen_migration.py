#!/usr/bin/env python3
"""Build database/migrations/5233-lighthouse-in-the-papers.sql from clips.tsv."""
import csv, os

S = os.path.dirname(os.path.abspath(__file__))
OUT = '/srv/footballhome/database/migrations/5233-lighthouse-in-the-papers.sql'
MIG = os.path.basename(OUT)

def q(s):
    return 'NULL' if s is None or s == '' else "'" + s.replace("'", "''") + "'"

ERAS = [  # (sort, years, title, intro, first_date, last_date)
    (1, '1886–1900', "The Lighthouse and its Boys' Club",
     "Esther Kelly ran a mission for Kensington's mill workers out of a building on Lehigh Avenue that "
     "locals called the Lighthouse. Her 1945 obituary dates the start to 1886; club lore says 1893. "
     "In the late 1890s the Church Club of Philadelphia joined her to start a boys' club, and in 1900 "
     "they laid the corner-stone of its building at Somerset and Howard.",
     '1800-01-01', '1900-12-31'),
    (2, '1901–1929', 'Front & Erie',
     "By 1906 Lighthouse teams were playing association football at Front Street and Erie Avenue, "
     "with cricket and other sports alongside. Through the 1920s the club won league titles, ran seven "
     "and eight teams a season, and the papers called it the centre of soccer in the city.",
     '1901-01-01', '1929-12-31'),
    (3, '1937–1945', 'The founder honoured',
     "Philadelphia named Esther Kelly Bradford its outstanding woman of 1937. She died in 1945, "
     "when the Lighthouse ran a men's club, a boys' club, a women and girls' club, a day nursery "
     "and a music school.",
     '1937-01-01', '1945-12-31'),
    (4, '1938–1967', 'National junior champions',
     "Five national junior titles (the cup now called the McGuire Cup): 1938 at Bridgeville, PA; "
     "1948 at Holmes Stadium; 1949 in St. Louis; and 1957 and 1967 at home on Lighthouse Field.",
     '1938-01-01', '1967-12-31'),
    (5, '1952–1972', 'The city’s soccer ground',
     "Lighthouse Field at Front & Erie was where Philadelphia staged big soccer: Manchester United "
     "in 1952, the American Soccer League champion Uhrik Truckers in 1955, and league soccer into "
     "the 1970s.",
     None, None),
    (6, '1994–2026', 'Remembered',
     "Later papers keep coming back to Lighthouse: the 1994 World Cup, the old Somerset Street "
     "clubhouse still in use as a PAL centre, and the 2026 World Cup coming to Philadelphia.",
     '1990-01-01', '2100-01-01'),
]
CITY_GROUND = {'1952-05-12', '1955-04-04', '1972-04-09'}
TITLES = {'1938-05-30', '1948-06-14', '1949-05-22', '1957-07-01', '1967-06-26'}

def era_for(date):
    if date in CITY_GROUND:
        return 5
    if date in TITLES:
        return 4
    for sort, _, _, _, a, b in ERAS:
        if a and a <= date <= b and sort not in (4, 5):
            return sort
    raise SystemExit('no era for ' + date)

rows = list(csv.DictReader(open(f'{S}/clips.tsv'), delimiter='\t'))
papers = sorted({r['paper'] for r in rows})

L = []
L.append(f"""-- 5233 — 📰 Lighthouse in the Papers: a newspaper history of the club for Marketing → Profiles.
-- Owner 12/01: "in marketing profiles do research on lighthouse and make a whole history using newspapers in
-- browser … like we did with Brian Breslin … this should go into db though too".
-- Research: Newspapers.com (owner's subscription, read in Chrome) + Library of Congress Chronicling America
-- (public domain, IIIF crops). Summaries say what each clipping says; nothing is embellished. Clipping images
-- live in frontend/exhibit/lighthouse-papers-clips/ — post-1990 articles are cited only (no image: copyright).
-- Tables are generic (any profile): profiles → profile_eras → profile_clippings, newspapers normalised.
-- Rendered by /exhibit/lighthouse-in-the-papers.html and the /profiles/ landing via /api/public/profiles.
BEGIN;

CREATE TABLE IF NOT EXISTS profiles (
    id          serial PRIMARY KEY,
    slug        text NOT NULL UNIQUE,
    name        text NOT NULL,
    kicker      text NOT NULL DEFAULT '',
    blurb       text NOT NULL DEFAULT '',
    links_label text NOT NULL DEFAULT '',
    intro       text NOT NULL DEFAULT '',
    thumb_url   text,
    page_url    text NOT NULL,
    sort_order  integer NOT NULL DEFAULT 0,
    is_active   boolean NOT NULL DEFAULT true,
    created_at  timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS newspapers (
    id   serial PRIMARY KEY,
    name text NOT NULL UNIQUE
);

CREATE TABLE IF NOT EXISTS profile_eras (
    id         serial PRIMARY KEY,
    profile_id integer NOT NULL REFERENCES profiles(id) ON DELETE CASCADE,
    sort_order integer NOT NULL,
    years      text NOT NULL,
    title      text NOT NULL,
    intro      text NOT NULL DEFAULT '',
    UNIQUE (profile_id, sort_order)
);

CREATE TABLE IF NOT EXISTS profile_clippings (
    id           serial PRIMARY KEY,
    profile_id   integer NOT NULL REFERENCES profiles(id) ON DELETE CASCADE,
    era_id       integer NOT NULL REFERENCES profile_eras(id) ON DELETE CASCADE,
    newspaper_id integer NOT NULL REFERENCES newspapers(id),
    published_on date NOT NULL,
    page_label   text NOT NULL DEFAULT '',
    source       text NOT NULL CHECK (source IN ('newspapers.com', 'loc.gov')),
    source_ref   text NOT NULL,
    headline     text NOT NULL,
    summary      text NOT NULL,
    image_path   text,
    UNIQUE (profile_id, source, source_ref)
);
CREATE INDEX IF NOT EXISTS profile_clippings_profile_idx ON profile_clippings (profile_id, published_on);

INSERT INTO profiles (slug, name, kicker, blurb, links_label, intro, thumb_url, page_url, sort_order) VALUES
 ('lighthouse', 'Lighthouse in the Papers', 'The club',
  {q("A history of the Lighthouse told by the newspapers that covered it: Esther Kelly's Kensington mission, the Boys' Club, Front & Erie, five national junior titles, and the field where Philadelphia played its big games.")},
  'Clippings · Eras · Sources →',
  {q("This history is built from newspaper clippings. Each entry gives the paper, the date and the page, and the summary only says what that clipping says. Where papers disagree, as they do on the founding year, the disagreement is left in.")},
  '/exhibit/lighthouse-papers-clips/1957-07-01_176050955.png', '/exhibit/lighthouse-in-the-papers.html', 1),
 ('brian-breslin', 'Brian Breslin', 'In memory',
  {q("Archbishop Ryan & Bucknell — soccer, cross country, track. Physics and mathematics. In the papers 116 times, and never mentioned one of them.")},
  'Video · Eulogy · Brian in the Papers · Stats →', '',
  '/exhibit/video/brian-breslin-poster.jpg', '/exhibit/brian-breslin.html', 2)
ON CONFLICT (slug) DO NOTHING;

INSERT INTO newspapers (name) VALUES
""")
L.append(',\n'.join(f' ({q(p)})' for p in papers) + '\nON CONFLICT (name) DO NOTHING;\n')
L.append('INSERT INTO profile_eras (profile_id, sort_order, years, title, intro)\nSELECT p.id, v.s, v.y, v.t, v.i FROM profiles p, (VALUES\n')
L.append(',\n'.join(f' ({s}, {q(y)}, {q(t)}, {q(i)})' for s, y, t, i, _, _ in ERAS))
L.append("\n) AS v(s, y, t, i) WHERE p.slug = 'lighthouse'\nON CONFLICT (profile_id, sort_order) DO NOTHING;\n\n")
L.append('INSERT INTO profile_clippings (profile_id, era_id, newspaper_id, published_on, page_label, source, source_ref, headline, summary, image_path)\n'
         'SELECT p.id, e.id, n.id, v.d::date, v.pg, v.src, v.ref, v.h, v.sm, v.img\n'
         'FROM (VALUES\n')
vals = []
for r in sorted(rows, key=lambda r: r['date']):
    img = f"/exhibit/lighthouse-papers-clips/{r['clip']}" if r['clip'] else ''
    vals.append(f" ({era_for(r['date'])}, {q(r['paper'])}, {q(r['date'])}, {q(r['page'])}, {q(r['source'])}, "
                f"{q(r['source_id'])}, {q(r['headline'])}, {q(r['summary'])}, {q(img)})")
L.append(',\n'.join(vals))
L.append("""
) AS v(era, paper, d, pg, src, ref, h, sm, img)
JOIN profiles p ON p.slug = 'lighthouse'
JOIN profile_eras e ON e.profile_id = p.id AND e.sort_order = v.era
JOIN newspapers n ON n.name = v.paper
ON CONFLICT (profile_id, source, source_ref) DO NOTHING;

""")
L.append(f"INSERT INTO schema_migrations (filename) VALUES ('{MIG}') ON CONFLICT DO NOTHING;\nCOMMIT;\n")
open(OUT, 'w').write(''.join(L))
print('wrote', OUT, len(rows), 'clippings')
