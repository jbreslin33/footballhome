#!/usr/bin/env python3
"""📰 Is a downloaded page about OUR Lighthouse?  Read the newsprint around each "Lighthouse" hit (mig 5420).

Owner 12/05: "also just lighthouse can be used and we can cull it out after right?" · "based on surronding text".
For every page the phone saved whose paper_search_hits row has no verdict yet:
  * cut a window around each hit box (lh_hits_*.json, the viewer's highlight boxes) out of the full page JPG
  * Tesseract (the fh-ocr container, scripts/setup/setup-ocr.sh) reads them
  * relevance.text_verdict() → ours (→ a profile_mentions row: it goes on the page) · left_out · unsure,
    with the reason and the text read; left_out / unsure are listed at the bottom of Lighthouse in the Papers.
Runs in papers-crop.service after crop_pages.py.  --redo-place also re-reads the pages the 12/02 place rule let in
(owner: "you can go through again later") — they are only marked, never taken off the page by this script.
usage: check_text.py [--limit N] [--redo-place]
"""
import glob, json, os, re, shutil, subprocess, sys, tempfile
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import relevance

Image.MAX_IMAGE_PIXELS = None
ROOT = '/srv/footballhome'
SRC = f'{ROOT}/archive/newspapers-fullres/lighthouse'
PSQL = ['sudo', '-n', 'podman', 'exec', '-i', 'footballhome_db', 'psql', '-U', 'footballhome_user',
        '-d', 'footballhome', '-XAtq', '-v', 'ON_ERROR_STOP=1']
# OMP_THREAD_LIMIT=1: on this busy 4-core box Tesseract's own threads fight each other (minutes per window)
OCR = ['sudo', '-n', 'podman', 'run', '--rm', '--network=none', '-e', 'OMP_THREAD_LIMIT=1', '-v']
LIMIT = int(sys.argv[sys.argv.index('--limit') + 1]) if '--limit' in sys.argv else 40
REDO_PLACE = '--redo-place' in sys.argv

def psql(sql):
    r = subprocess.run(PSQL, input=sql, capture_output=True, text=True)
    if r.returncode:
        sys.exit('check_text: ' + r.stderr.strip())
    return r.stdout

q = lambda s: "'" + str(s).replace("'", "''") + "'"
want = "h.verdict IS NULL" + (" OR (h.verdict = 'ours' AND h.verdict_by = 'place')" if REDO_PLACE else "")
rows = [l.split('\t') for l in psql(f"""
SELECT f.image_id, f.file_name FROM paper_page_fetches f JOIN paper_search_hits h ON h.image_id = f.image_id
 WHERE f.status = 'saved' AND f.file_name IS NOT NULL AND ({want})
 ORDER BY f.saved_at LIMIT {LIMIT};
""").replace('|', '\t').splitlines() if l.strip()]
if not rows:
    print('check_text: nothing new to read'); sys.exit(0)

hits = {}
for f in glob.glob(f'{SRC}/lh_hits_*.json'):
    try:
        hits.update(json.load(open(f)))
    except ValueError:
        pass

tmp = tempfile.mkdtemp(prefix='fh-ocr-')
os.chmod(tmp, 0o777)
plan = {}
for image_id, fn in rows:
    path = f'{SRC}/{fn}'
    if not os.path.exists(path):
        continue
    im = Image.open(path).convert('L')
    W, H = im.size
    rec = hits.get(image_id) or {}
    sx = W / rec['w'] if rec.get('w') else 0.5
    sy = H / rec['h'] if rec.get('h') else 0.5
    boxes = sorted(((x * sx, y * sy, (x + w) * sx, (y + h) * sy) for x, y, w, h in rec.get('hits') or []),
                   key=lambda b: -(b[3] - b[1]))[:6]
    parts = []
    if boxes:
        col = W / 7
        for n, (x0, y0, x1, y1) in enumerate(boxes):
            cx = (x0 + x1) / 2
            box = (int(max(0, cx - col)), int(max(0, y0 - H * 0.05)), int(min(W, cx + col)), int(min(H, y1 + H * 0.08)))
            parts.append(f'{image_id}_{n}.png')
            im.crop(box).save(f'{tmp}/{parts[-1]}')
    else:                                  # no highlight boxes: read the whole page
        im.thumbnail((5000, 5000))
        parts.append(f'{image_id}_all.png')
        im.save(f'{tmp}/{parts[-1]}')
    plan[image_id] = parts

r = subprocess.run(OCR + [f'{tmp}:/w', 'localhost/fh-ocr', 'sh', '-c',
                          'for f in /w/*.png; do tesseract "$f" "${f%.png}" >/dev/null 2>&1; done; '
                          f'chown -R {os.getuid()}:{os.getgid()} /w'],
                   capture_output=True, text=True)
if r.returncode:
    shutil.rmtree(tmp, ignore_errors=True)
    sys.exit('check_text: tesseract failed: ' + r.stderr.strip()[-400:])

sql, tally = ['BEGIN;'], {}
for image_id, parts in plan.items():
    text = ' \n '.join(open(f'{tmp}/{p[:-4]}.txt', errors='replace').read() for p in parts if os.path.exists(f'{tmp}/{p[:-4]}.txt'))
    verdict, why = relevance.text_verdict(text)
    t = re.sub(r'\s+', ' ', text)
    m = re.search(relevance.LH, t, re.I)
    snippet = t[max(0, m.start() - 200): m.end() + 250].strip() if m else t[:400].strip()
    tally[verdict] = tally.get(verdict, 0) + 1
    if REDO_PLACE:
        # marked, never taken off the page here: verdict_by 'place+text' (the owner decides; 'text_says' keeps the read)
        sql.append(f"""UPDATE paper_search_hits SET snippet = {q(snippet)}, verdict_by = 'place+text',
       verdict_reason = verdict_reason || ' · text: ' || {q(verdict + ' — ' + why)}
 WHERE image_id = {q(image_id)} AND verdict = 'ours' AND verdict_by = 'place';""")
    sql.append(f"""UPDATE paper_search_hits SET verdict = {q(verdict)}, verdict_by = 'text', verdict_reason = {q(why)},
       snippet = {q(snippet)}, verdict_at = now() WHERE image_id = {q(image_id)} AND verdict IS NULL;""")
    if verdict == 'ours':
        sql.append(f"""INSERT INTO publications (name) SELECT h.publication FROM paper_search_hits h
 WHERE h.image_id = {q(image_id)} AND h.publication <> '' ON CONFLICT (name) DO NOTHING;
INSERT INTO profile_mentions (profile_id, publication_id, published_on, year, page_label, place, source, source_ref, hits, snippet, queries)
SELECT (SELECT id FROM profiles WHERE slug = 'lighthouse'), p.id, h.published_on, extract(year FROM h.published_on)::int, h.page_label, h.place, 'newspapers.com', h.image_id,
       h.hits, left({q(snippet)}, 500), h.terms
  FROM paper_search_hits h JOIN publications p ON p.name = h.publication
 WHERE h.image_id = {q(image_id)} ON CONFLICT (profile_id, source, source_ref) DO NOTHING;
UPDATE paper_page_fetches f SET mention_id = m.id FROM profile_mentions m
 WHERE f.image_id = {q(image_id)} AND f.mention_id IS NULL AND m.source = 'newspapers.com' AND m.source_ref = f.image_id;""")
sql.append('COMMIT;')
psql('\n'.join(sql))
shutil.rmtree(tmp, ignore_errors=True)
print('check_text: read ' + str(len(plan)) + ' pages — ' + ', '.join(f'{k} {v}' for k, v in sorted(tally.items())))
