#!/usr/bin/env python3
"""Cut the Lighthouse article out of each downloaded Newspapers.com full page (the Brian Breslin method).

Inputs (archive/newspapers-fullres/lighthouse/):
  *.jpg              full pages saved with the site's own Print/Download → Entire Page → Save as JPG
  lh_hits_*.json     {image_id: {w, h, title, hits: [[x, y, w, h], ...]}} — the viewer's "Lighthouse" highlight
                     boxes in the page's own pixel grid, recorded by the in-browser page runner

Output: frontend/exhibit/lighthouse-papers-clips/pages/<image_id>.jpg — one crop per page: a column-wide box
around the cluster of hits (a news column is ~1/7 of the page), scaled to 900 px wide.
Prints a TSV (image_id, crop path, hit count) for load_page_clips.py.
usage: crop_pages.py [--redo]   (--redo re-cuts crops that already exist)
"""
import glob, json, os, re, sys
from datetime import datetime
from PIL import Image

Image.MAX_IMAGE_PIXELS = None
ROOT = '/srv/footballhome'
SRC = f'{ROOT}/archive/newspapers-fullres/lighthouse'
OUT = f'{ROOT}/frontend/exhibit/lighthouse-papers-clips/pages'
os.makedirs(OUT, exist_ok=True)

REDO = '--redo' in sys.argv
hits = {}
for f in sorted(glob.glob(f'{SRC}/lh_hits_*.json')):
    hits.update(json.load(open(f)))

def norm(s):
    return re.sub(r'[^a-z0-9]', '', s.lower())

# "Jan 19, 1907, page 10 - The Philadelphia Inquirer" → key (paper, date, page)
def key_from_title(t):
    m = re.match(r'(\w{3}) (\d{2}), (\d{4}), page (\S+) - (.+)$', t or '')
    if not m:
        return None
    d = datetime.strptime(f'{m.group(1)} {m.group(2)} {m.group(3)}', '%b %d %Y').date()
    return (norm(m.group(5)), d.isoformat(), m.group(4).lstrip('0'))

# "The_Philadelphia_Inquirer_1907_01_19_Page_10.jpg" / "Evening_Public_Ledger_1916_12_08_17.jpg"
def key_from_file(fn):
    m = re.match(r'(.+?)_(\d{4})_(\d{2})_(\d{2})_(?:Page_)?([^._]+)(?: \(\d+\))?\.jpg$', os.path.basename(fn))
    if not m:
        return None
    return (norm(m.group(1).replace('_', ' ')), f'{m.group(2)}-{m.group(3)}-{m.group(4)}', m.group(5).lstrip('0'))

files = {}
for f in glob.glob(f'{SRC}/*.jpg'):
    k = key_from_file(f)
    if k and k not in files:
        files[k] = f

def scaled_boxes(rec, W, H):
    # the first few pages were recorded before the runner noted page size: the JPG is half the viewer grid
    sx = W / rec['w'] if rec.get('w') else 0.5
    sy = H / rec['h'] if rec.get('h') else 0.5
    return [(x * sx, y * sy, (x + w) * sx, (y + h) * sy) for x, y, w, h in rec['hits']]

def crop_box(boxes, W, H):
    # anchor on the biggest (headline-sized) hit; keep the hits in the same column band near it
    anchor = max(boxes, key=lambda b: b[3] - b[1])
    near = [b for b in boxes if abs(b[1] - anchor[1]) < H / 5 and abs(b[0] - anchor[0]) < W / 3]
    x0, y0 = min(b[0] for b in near), min(b[1] for b in near)
    x1, y1 = max(b[2] for b in near), max(b[3] for b in near)
    col = W / 7                                   # a news column is ~1/7 of the page
    cx = (x0 + x1) / 2
    half_w = max((x1 - x0) / 2 + col * 0.3, col * 0.8)
    left, right = max(0, cx - half_w), min(W, cx + half_w)
    # owner 12/02: crops cut the article short — more above (headline) and much more below (the story)
    top, bottom = max(0, y0 - H * 0.12), min(H, y1 + H * 0.28)
    return int(left), int(top), int(right), int(bottom)

def highlight(im, boxes, box):
    """Yellow marker over every Lighthouse hit inside the crop, like the Newspapers.com viewer."""
    from PIL import ImageDraw
    rgb = im.convert('RGB')
    layer = Image.new('RGB', rgb.size, (255, 214, 0))
    mask = Image.new('L', rgb.size, 0)
    d = ImageDraw.Draw(mask)
    l, t = box[0], box[1]
    for b in boxes:
        if b[2] > box[0] and b[0] < box[2] and b[3] > box[1] and b[1] < box[3]:
            d.rectangle([b[0] - l - 4, b[1] - t - 3, b[2] - l + 4, b[3] - t + 3], fill=110)
    return Image.composite(layer, rgb, mask)

rows, missing = [], 0
for img_id, rec in hits.items():
    k = key_from_title(rec.get('title'))
    f = files.get(k) if k else None
    if not f or not rec.get('hits'):
        missing += 1
        continue
    out = f'{OUT}/{img_id}.jpg'
    if REDO or not os.path.exists(out):
        im = Image.open(f).convert('L')
        boxes = scaled_boxes(rec, *im.size)
        box = crop_box(boxes, *im.size)
        c = highlight(im.crop(box), boxes, box)
        if c.width > 900:
            c = c.resize((900, int(c.height * 900 / c.width)), Image.LANCZOS)
        c.save(out, quality=82)
    rows.append((img_id, os.path.relpath(out, f'{ROOT}/frontend'), len(rec['hits'])))

# index the page runs from (no backend change needed): every image id that has a crop
done = sorted(os.path.basename(f)[:-4] for f in glob.glob(f'{OUT}/*.jpg'))
json.dump(done, open(f'{OUT}/index.json', 'w'))
for r in rows:
    print('\t'.join(map(str, r)))
print(f'# {len(rows)} crops, {missing} pages waiting for their JPG or with no hits', file=sys.stderr)
