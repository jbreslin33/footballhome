#!/usr/bin/env python3
"""Write the migration that lists every page the 12/02 "Lighthouse Boys" harvest found but the page left out
(paper outside PA/NJ/DE, or outside Philadelphia before 1897 — relevance.newspapers_com_ok) in paper_search_hits as
verdict 'left_out', so the owner can go through them at the bottom of Lighthouse in the Papers (mig 5420).
usage: gen_left_out.py MIGRATION_NUMBER"""
import glob, json, os, re, sys
from datetime import datetime
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import relevance
num = sys.argv[1]
ROOT = '/srv/footballhome'
rows = {}
for f in sorted(glob.glob(f'{ROOT}/archive/newspapers-fullres/lh_lighthouse-boys_*.json')):
    for r in json.load(open(f))['results']:
        if not re.fullmatch(r'\d+', r.get('id', '')) or r['id'] in rows:
            continue
        paper, _, page = (r.get('paper') or '').replace('\xa0', ' ').partition('•')
        page = re.sub(r'^\s*Page\s*', '', page).strip()
        try:
            day = datetime.strptime(re.sub(r'^[A-Za-z]+,\s*', '', r.get('date', '')), '%B %d, %Y').date()
        except ValueError:
            day = None
        place = r.get('place') or ''
        if relevance.newspapers_com_ok(place, day.year if day else None):
            continue        # in the Philadelphia area: already on the page (or post-1990 cited)
        why = ('paper outside Pennsylvania, New Jersey and Delaware' if not relevance.REGION.search(place)
               else 'outside Philadelphia before the Boys’ Club began (1897)')
        rows[r['id']] = (day, paper.strip(), page, place, r.get('hits'), why)
q = lambda s: "'" + str(s).replace("'", "''") + "'"
vals = ',\n'.join(f"({q(i)}, {q(d) + '::date' if d else 'NULL'}, {q(p)}, {q(pg)}, {q(pl)}, {h if h is not None else 'NULL'}, {q(w)})"
                  for i, (d, p, pg, pl, h, w) in sorted(rows.items(), key=lambda kv: str(kv[1][0])))
out = f"""-- {num}: 📰 The pages the 12/02 "Lighthouse Boys" search found but Lighthouse in the Papers left out ({len(rows)}),
-- listed for the owner at the bottom of the page (owner 12/05: "links to all Lighthouse stuff you left out because you
-- thout it was not the club … so i can go thrgugh them and you can go through again later").  Written by
-- scripts/profiles/lighthouse/gen_left_out.py from archive/newspapers-fullres/lh_lighthouse-boys_*.json.
BEGIN;
INSERT INTO paper_search_hits (image_id, published_on, publication, page_label, place, hits, terms, verdict, verdict_by, verdict_reason, verdict_at)
SELECT v.image_id, v.day, v.paper, v.page, v.place, v.hits, ARRAY['"Lighthouse Boys"'], 'left_out', 'place', v.why, now()
  FROM (VALUES
{vals}
  ) v(image_id, day, paper, page, place, hits, why)
ON CONFLICT (image_id) DO NOTHING;
COMMIT;
"""
open(f'{ROOT}/database/migrations/{num}-papers-left-out-listed.sql', 'w').write(out)
print(len(rows), 'left out')
