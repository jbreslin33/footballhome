#!/usr/bin/env python3
"""Every country's domestic league pyramid from Wikipedia's "List of association football competitions".

Each country sits under its confederation's "Domestic" heading as a table ("| [[J1 League]] ||1st-tier league||notes",
sometimes with a men / women colour column first) or a bullet list ("*[[Ghana Premier League]]: 1st-tier"). A league's
tier text may span tiers ("5th/6th-tier leagues"); its notes then break it down ("7th-tier: [[A]]<br />8th-tier: [[B]]").
Out: JSON list of {confed, country, gender, tier, name, wiki, group} — one row per league per tier.
Usage: parse_lafc.py <wikitext file> > leagues.json
"""
import json, re, sys

ORD = re.compile(r'(\d+)(?:st|nd|rd|th)')
LINK = re.compile(r'\[\[([^\]|]+)(?:\|([^\]]+))?\]\]')
ILL = re.compile(r'\{\{ill\|([^|}]+)[^}]*\}\}')

def clean(s):
    return ILL.sub(lambda m: '[[' + m.group(1) + ']]', s)

def plain(n):
    return re.sub(r'\s*\((?:division|league|football|soccer|[^)]*football[^)]*|[^)]*soccer[^)]*)\)$', '', n).strip()

def links(s):
    s = clean(s)
    return [(plain((m.group(2) or m.group(1)).strip()), m.group(1).strip()) for m in LINK.finditer(s)
            if not m.group(1).startswith(('File:', 'Image:', 'Category:', ':Category'))]

def tiers_of(text):
    """'5th/6th-tier leagues' -> [5, 6]; '1st-tier' -> [1]; '3rd to 5th tier' -> [3, 4, 5]."""
    if not re.search(r'tier|level', text, re.I): return []
    if re.search(r'defunct|former', text, re.I): return []
    if re.search(r'\btop[- ]tier|\bfirst[- ]tier', text, re.I): return [1]
    ns = [int(x) for x in ORD.findall(text)]
    if not ns: return []
    if len(ns) == 2 and ns[1] > ns[0] + 1 and re.search(r'\bto\b|–|-\s*\d', text): return list(range(ns[0], ns[1] + 1))
    return sorted(set(ns))

def gender_of(rec):
    r = rec.lower()
    if 'senior_women' in r or re.search(r"\bwomen|\bfemenin|\bfeminin|\bladies|\bfrauen", r): return 'women'
    if re.search(r'youth|under-\d|\bu-?\d\d\b|reserve|futsal|beach|amateur cup', r): return None
    return 'men'

def records(block):
    """table rows and bullet lines of one country's section"""
    out = []
    for part in re.split(r'\n\|-[^\n]*', block):
        lines = part.split('\n')
        bullets = [l for l in lines if l.startswith('*')]
        rest = '\n'.join(l for l in lines if not l.startswith('*'))
        out.extend(bullets)
        if '||' in rest or rest.strip().startswith('|'): out.append(rest)
    return out

def parse(src):
    out, confed, domestic = [], None, False
    for block in re.split(r'\n(?==)', src):
        h = re.match(r'(=+)\s*(.*?)\s*=+\s*(\n|$)', block)
        if not h: continue
        lvl, title = len(h.group(1)), re.sub(r'\[\[|\]\]', '', h.group(2))
        if lvl == 2: confed, domestic = title, False; continue
        if lvl == 3: domestic = title.lower().startswith('domestic'); continue
        if lvl == 4 and domestic: country = title
        elif lvl == 5 and domestic: pass   # "Leagues" / "Cups" under the country
        else: continue
        if lvl == 5 and title.lower().startswith('cup'): continue
        body = re.split(r"\n'''\s*(?:Indoor|Futsal|Beach)", block[h.end():])[0]   # outdoor only
        for rec in records(body):
            g = gender_of(rec)
            if g is None: continue
            if rec.startswith('*'):
                m = re.match(r'\*+\s*(.*?):\s*(.*)$', clean(rec))
                if not m: continue
                cells = [m.group(1), m.group(2)]
            else:
                cells = [c.strip() for c in re.split(r'\|\||\n\|(?!\|)', clean(rec))]
                cells = [c.lstrip('|').strip() for c in cells if c.strip('| \n')]
            ti = next((i for i, c in enumerate(cells) if tiers_of(re.sub(LINK, '', c)) and i > 0), None)
            if ti is None: continue
            name_l = links(cells[ti - 1])
            if not name_l: continue
            name, wiki = name_l[0]
            ts = tiers_of(re.sub(LINK, '', cells[ti]))
            notes = ' '.join(cells[ti + 1:])
            per = {}
            for part in re.split(r'<br\s*/?>|;\s', notes):
                m = re.match(r'\s*(\d+)(?:st|nd|rd|th)[- ]tier\s*:?\s*(.*)', part)
                if m and links(m.group(2)): per[int(m.group(1))] = links(m.group(2))
            grp = None if re.match(r'(several|various|regional|county|district|local|other)\b', name, re.I) else name   # a description, not a league
            if per and len(ts) > 1:
                for t, ls in sorted(per.items()):
                    for n, w in ls:
                        full = plain(w) if n in w and len(w) > len(n) else n   # the article's title names the league the division is in
                        out.append(dict(confed=confed, country=country, gender=g, tier=t, name=full, wiki=w, group=grp))
            else:
                for t in ts: out.append(dict(confed=confed, country=country, gender=g, tier=t, name=name, wiki=wiki, group=None))
    return out

def main():
    json.dump(parse(open(sys.argv[1], encoding='utf-8').read()), sys.stdout, ensure_ascii=False, indent=0)

if __name__ == '__main__':
    main()
