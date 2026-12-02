#!/usr/bin/env python3
"""Build a migration that loads every Lighthouse mention into profile_mentions (mig 5234 schema).

Sources (any that exist are used):
  archive/newspapers-fullres/lh_*.json   Newspapers.com search harvests saved from the owner's Chrome
  <scratch>/ia/all.json                  Internet Archive full-text hits (ia_harvest.py)
  <scratch>/loc/blocks.json              Library of Congress ALTO blocks mentioning Lighthouse (loc_harvest.py)

usage: load_mentions.py MIGRATION_NUMBER SCRATCH_DIR
Rows are ON CONFLICT DO NOTHING, so re-running with more harvest files is safe (new number each time).
"""
import glob, json, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import relevance  # owner 12/02: keep only OUR Lighthouse
from datetime import datetime

num, scratch = sys.argv[1], sys.argv[2]
ROOT = '/srv/footballhome'
OUT = f'{ROOT}/database/migrations/{num}-lighthouse-mentions.sql'

INST = re.compile(r"boys|girls|men'?s club|women|club|kensington|somerset|lehigh|mascher|kelly|bradford|soccer|"
                  r"football|field|settlement|nursery|music|eleven|booters|league|cup|basket|boxing|swim|baseball|"
                  r"champion|team|orchestra|band|camp|scout", re.I)

# A hit counts only when its own text ties it to the Kensington Lighthouse.
STRONG_NAME = re.compile(r"light\s*-?\s*house\s*(boys|b\.?\s*c\b|men'?s|girls'|women'?s club|a\.?\s*a\b|day nursery|music school|1893)", re.I)
GEO = re.compile(r"kensington|somerset|lehigh|mascher|front\s*(st|and)|erie\s*av|esther|kelly|bradford|philadelphia|phila\b|mcguire", re.I)
LH = re.compile(r"light\s*-?\s*house", re.I)

NOT_US = re.compile(r"(for|of) the blind|association for the blind|fresnel|lens|lighthouses|light-?keeper|coast guard|publishers|all-?stars|jazz|howard rumsey|hermosa|london|s\.w\.\s*\d|lloyd'?s register", re.I)

def strong(text):
    if NOT_US.search(text):
        return False
    return bool(STRONG_NAME.search(text) or (LH.search(text) and GEO.search(text)))

def q(s):
    return 'NULL' if s is None or s == '' else "'" + str(s).replace("'", "''") + "'"

def kind_for(title):
    t = (title or '').lower()
    if re.search(r'yearbook|serpentine|class of|seed:|record\b.*school|the \d{4} ', t): return 'yearbook'
    if re.search(r'congress|record|manual|legislat|report of|bulletin of the u', t): return 'government'
    if re.search(r'almanac|who\'?s who|guide', t): return 'almanac'
    if re.search(r'magazine|monthly|weekly|esquire|recreation|review|journal|life\b|zeitschrift', t): return 'magazine'
    if re.search(r'ledger|times|inquirer|news|gazette|tribune|herald|post|record|daily|evening|bulletin', t): return 'newspaper'
    return 'book'

rows = []   # (publication, kind, date, year, page, place, source, ref, hits, snippet, queries)

# ── Newspapers.com harvest files ────────────────────────────────────────────
for fn in sorted(glob.glob(f'{ROOT}/archive/newspapers-fullres/lh_*.json')):
    d = json.load(open(fn))
    job = d.get('job', os.path.basename(fn))
    for r in d.get('results', []):
        m = re.match(r'(.*?)\s*•\s*Page\s*(\S+)', r.get('paper') or '')
        pub, page = (m.group(1), m.group(2)) if m else (r.get('paper') or 'Unknown', '')
        try:
            dt = datetime.strptime(r.get('date', ''), '%A, %B %d, %Y').date()
        except ValueError:
            continue
        if not relevance.newspapers_com_ok(r.get('place'), dt.year):
            continue
        rows.append((pub.strip(), 'newspaper', dt.isoformat(), dt.year, page, r.get('place') or '',
                     'newspapers.com', r['id'], r.get('hits'), '', [job]))

# ── Internet Archive ────────────────────────────────────────────────────────
ia = f'{scratch}/ia/all.json'
if os.path.exists(ia):
    for ident, r in json.load(open(ia)).items():
        hl = [re.sub(r'\s+', ' ', h.replace('{{{', '').replace('}}}', '')).strip() for h in r.get('highlights', [])]
        if not any(strong(h) and relevance.text_ok(h) for h in hl):
            continue
        title = r.get('title') or ident
        title = title[0] if isinstance(title, list) else title
        date = None
        m = re.search(r'(\d{4}-\d{2}-\d{2})', ident)
        if m: date = m.group(1)
        year = int(date[:4]) if date else (int(str(r['year'])[:4]) if r.get('year') else None)
        pub = re.sub(r'\s*-\s*\d{4}-\d{2}-\d{2}.*$', '', title).strip().rstrip('.')
        rows.append((pub[:200], kind_for(pub), date, year, '', '', 'archive.org', ident, len(hl),
                     ' … '.join(hl)[:1200], r.get('queries', [])))

# ── Library of Congress ─────────────────────────────────────────────────────
loc = f'{scratch}/loc/blocks.json'
if os.path.exists(loc):
    for pid, r in json.load(open(loc)).items():
        bl = [b for b in (r.get('blocks') or []) if relevance.text_ok(b['text'])]
        if not bl:
            continue
        title = (r.get('title') or '').split('(')[0].strip().title() or 'Library of Congress newspaper'
        ref = 'loc:' + pid.split('/resource/')[-1]
        snip = ' … '.join(re.sub(r'\s+', ' ', b['text'])[:400] for b in bl)[:1200]
        page = str(int(r['page'])) if (r.get('page') or '').isdigit() else ''
        rows.append((title, 'newspaper', r['date'], int(r['date'][:4]), page, 'Philadelphia, Pennsylvania',
                     'loc.gov', ref, len(bl), snip, ['loc:lighthouse']))

# de-dupe by (source, ref), merging query tags
seen = {}
for r in rows:
    k = (r[6], r[7])
    if k in seen:
        seen[k][10].extend(x for x in r[10] if x not in seen[k][10])
    else:
        seen[k] = list(r)
rows = sorted(seen.values(), key=lambda r: (r[3] or 9999, r[2] or '', r[0]))

pubs = {}
for r in rows:
    pubs.setdefault(r[0], r[1])

L = [f"""-- {num} — 📰 Lighthouse: every mention in print, loaded into profile_mentions (mig 5234).
-- Generated by scripts/profiles/lighthouse/load_mentions.py from Newspapers.com harvests (owner's Chrome),
-- Internet Archive full text and Library of Congress OCR. {len(rows)} rows. Owner 12/01: "i want every thing".
BEGIN;
INSERT INTO publications (name, kind) VALUES
"""]
L.append(',\n'.join(f' ({q(p)}, {q(k)})' for p, k in sorted(pubs.items())))
L.append('\nON CONFLICT (name) DO NOTHING;\n\n')
for i in range(0, len(rows), 2000):
    chunk = rows[i:i + 2000]
    L.append('INSERT INTO profile_mentions (profile_id, publication_id, published_on, year, page_label, place, source, '
             'source_ref, hits, snippet, queries)\nSELECT p.id, pu.id, v.d::date, v.y, v.pg, v.pl, v.src, v.ref, v.h, v.sn, '
             'v.qs::text[]\nFROM (VALUES\n')
    L.append(',\n'.join(
        f" ({q(r[0])}, {q(r[2])}, {r[3] if r[3] else 'NULL'}::int, {q(r[4]) if r[4] else chr(39)*2}, "
        f"{q(r[5]) if r[5] else chr(39)*2}, {q(r[6])}, {q(r[7])}, {r[8] if r[8] is not None else 'NULL'}::int, "
        f"{q(r[9]) if r[9] else chr(39)*2}, {q('{' + ','.join(json.dumps(x) for x in r[10]) + '}')})"
        for r in chunk))
    L.append("\n) AS v(pub, d, y, pg, pl, src, ref, h, sn, qs)\nJOIN profiles p ON p.slug = 'lighthouse'\n"
             "JOIN publications pu ON pu.name = v.pub\nON CONFLICT (profile_id, source, source_ref) DO UPDATE\n"
             "  SET queries = (SELECT array_agg(DISTINCT x) FROM unnest(profile_mentions.queries || EXCLUDED.queries) x);\n\n")
L.append("""-- link mentions to the curated clippings already written up
UPDATE profile_mentions m SET clipping_id = c.id
  FROM profile_clippings c
 WHERE m.clipping_id IS NULL AND m.profile_id = c.profile_id AND m.source = c.source AND m.source_ref = c.source_ref;
""")
L.append(f"INSERT INTO schema_migrations (filename) VALUES ('{os.path.basename(OUT)}') ON CONFLICT DO NOTHING;\nCOMMIT;\n")
open(OUT, 'w').write(''.join(L))
from collections import Counter
print('wrote', OUT, len(rows), 'rows', dict(Counter(r[6] for r in rows)))
