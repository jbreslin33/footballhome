#!/usr/bin/env python3
"""loc_page.py LCCN DATE SEQ OUT_PREFIX [regex] -> dumps LH text blocks + bboxes, saves page info json"""
import sys, json, re, urllib.request, xml.etree.ElementTree as ET
lccn, date, seq, out = sys.argv[1:5]
rx = re.compile(sys.argv[5] if len(sys.argv) > 5 else r'light\s*-?\s*house', re.I)
UA = {'User-Agent': 'Mozilla/5.0 (club history research)'}
def get(u):
    return urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=120).read()
pg = json.loads(get(f'https://www.loc.gov/resource/{lccn}/{date}/ed-1/?sp={seq}&fo=json&at=page'))['page']
xml = next(f['url'] for f in pg if f.get('mimetype') == 'text/xml')
info = next(f['info'] for f in pg if f.get('info'))
root = ET.fromstring(get(xml)); ns = root.tag.split('}')[0] + '}'
page = root.find(f'.//{ns}Page'); W, H = float(page.get('WIDTH')), float(page.get('HEIGHT'))
blocks = []
for tb in root.iter(f'{ns}TextBlock'):
    txt = '\n'.join(' '.join(s.get('CONTENT','') for s in tl.iter(f'{ns}String')) for tl in tb.iter(f'{ns}TextLine'))
    blocks.append(dict(id=tb.get('ID'), x=float(tb.get('HPOS')), y=float(tb.get('VPOS')), w=float(tb.get('WIDTH')), h=float(tb.get('HEIGHT')), text=txt))
json.dump(dict(W=W, H=H, iiif=info.rsplit('/info.json',1)[0], blocks=blocks), open(out + '.json', 'w'))
for i, b in enumerate(blocks):
    if rx.search(b['text']):
        print(f"#{i} x{b['x']:.0f} y{b['y']:.0f} w{b['w']:.0f} h{b['h']:.0f} :: {b['text'][:600]!r}")
print('W', W, 'H', H)
