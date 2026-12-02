#!/usr/bin/env python3
# addclip.py DATE SOURCE_ID PAPER PAGE "HEADLINE" "SUMMARY" [screenshot-path|latest|none]
import sys, glob, os, shutil, csv
S = os.path.dirname(os.path.abspath(__file__))
D = '/srv/footballhome/frontend/exhibit/lighthouse-papers-clips'
date, sid, paper, page, head, summ = sys.argv[1:7]
src = sys.argv[7] if len(sys.argv) > 7 else 'latest'
clip = ''
if src != 'none':
    if src == 'latest':
        src = max(glob.glob('/tmp/claude-chrome-screenshots-*/*.png'), key=os.path.getmtime)
    clip = f'{date}_{sid}.png'
    n = 2
    while os.path.exists(f'{D}/{clip}') and src != f'{D}/{clip}':
        clip = f'{date}_{sid}_{n}.png'; n += 1
    shutil.copy(src, f'{D}/{clip}')
source = 'loc.gov' if sid.startswith('loc') else 'newspapers.com'
with open(f'{S}/clips.tsv', 'a', newline='') as f:
    csv.writer(f, delimiter='\t', lineterminator='\n').writerow([date, paper, page, source, sid, head, summ, clip])
print('ok', clip, sum(1 for _ in open(f'{S}/clips.tsv')) - 1, 'clips')
