#!/usr/bin/env python3
"""Arrival receipts for the newspapers.com page runner (owner 12/04: wait for the upload before the next download,
"so we don't happen like last time" — downloads had silently stopped while the runner counted pages done).

For every full page in archive/newspapers-fullres/lighthouse/ write a 1x1 GIF at
frontend/exhibit/lighthouse-papers-clips/arrived/<paper>_<yyyy-mm-dd>_<page>.gif (same key as crop_pages.py).
The runner in the owner's Chrome loads that URL as an <img>: load = the server has the page, error = not yet.
usage: arrived_markers.py [--loop]   (--loop: every 10 s)
"""
import base64, glob, os, re, sys, time

ROOT = '/srv/footballhome'
SRC = f'{ROOT}/archive/newspapers-fullres/lighthouse'
OUT = f'{ROOT}/frontend/exhibit/lighthouse-papers-clips/arrived'
GIF = base64.b64decode('R0lGODlhAQABAIAAAP///wAAACH5BAEAAAAALAAAAAABAAEAAAICRAEAOw==')
os.makedirs(OUT, exist_ok=True)

def norm(s):
    return re.sub(r'[^a-z0-9]', '', s.lower())

def key_from_file(fn):
    m = re.match(r'(.+?)_(\d{4})_(\d{2})_(\d{2})_(?:Page_)?([^._]+)(?: \(\d+\))?\.jpg$', os.path.basename(fn))
    if not m:
        return None
    return f"{norm(m.group(1).replace('_', ' '))}_{m.group(2)}-{m.group(3)}-{m.group(4)}_{m.group(5).lstrip('0')}"

def once():
    for f in glob.glob(f'{SRC}/*.jpg'):
        k = key_from_file(f)
        if k and not os.path.exists(f'{OUT}/{k}.gif'):
            with open(f'{OUT}/{k}.gif', 'wb') as g:
                g.write(GIF)

once()
while '--loop' in sys.argv:
    time.sleep(10)
    once()
