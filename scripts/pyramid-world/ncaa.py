#!/usr/bin/env python3
"""The NCAA men's soccer pyramid (owner 12/01: "ncaa in us would start at 4th divions for d1" · "ncaa is not affiliated
with us soccer"): Division I conferences on the US pyramid's level 4, Division II on 5, Division III on 6.

Division I / II: every current men's soccer program and its conference (Wikipedia "List of NCAA Division I / II men's
soccer programs") → each conference with its school count. Division III has no such list: its current conferences
(Wikipedia "List of NCAA conferences", Division III table) with their member count — nearly all sponsor men's soccer.
Prints SQL (replaces the usa-ncaa pyramid's leagues).
"""
import collections, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from load import fetch, q

LINK = re.compile(r'\[\[([^\]|]+)(?:\|([^\]]+))?\]\]')

def conf(name):
    name = name.split('#')[0].strip()
    if 'independent' in name.lower(): return 'Independents'
    return re.sub(r'\s*\(NCAA\)$', '', name)

def programs(page):
    """{conference: schools} from a men's soccer programs list's first table (Conference = its last column)."""
    text = fetch(page)
    table = text.split('{|', 1)[1].split('\n|}', 1)[0]
    head = '\n'.join(l[1:] for l in table.split('\n') if l.startswith('!'))
    cols = [c.split('|')[-1].strip() for c in re.split(r'!!|\n', head)]
    ci = next(i for i, c in enumerate(cols) if c.lower().startswith('conference'))
    count = collections.Counter()
    for row in re.split(r'\n\|-[^\n]*', table)[1:]:
        cells = re.split(r'\n\|(?!\|)|\|\|', row.lstrip('\n'))
        if cells and cells[0].startswith('|'): cells[0] = cells[0][1:]
        if len(cells) <= ci: continue
        m = LINK.search(cells[ci])
        name = (m.group(1) if m else re.sub(r'\{\{.*?\}\}|<.*?>', '', cells[ci])).strip()
        if name: count[conf(name)] += 1
    return count

def d3():
    text = fetch('List of NCAA conferences')
    sec = text.split('==Division III==', 1)[1].split('{|', 1)[1].split('\n|}', 1)[0]
    out = collections.Counter()
    for row in re.split(r'\n\|-[^\n]*', sec)[1:]:
        cells = [c.strip() for c in re.split(r'\|\|', row.lstrip('\n|'))]
        m = LINK.search(cells[0]) if cells else None
        if not m: continue
        n = re.match(r'\s*(\d+)', cells[3]) if len(cells) > 3 else None
        out[conf(m.group(1))] += int(n.group(1)) if n else 0
    return out

def main():
    tiers = [(1, programs("List of NCAA Division I men's soccer programs")),
             (2, programs("List of NCAA Division II men's soccer programs")),
             (3, d3())]
    src = "https://en.wikipedia.org/wiki/List_of_NCAA_Division_I_men%27s_soccer_programs"
    out = ['BEGIN;',
           "INSERT INTO world_pyramids (country_id, slug, name, top_level, affiliated, source_url, fetched_at, sort_order) "
           "SELECT id, 'usa-ncaa', 'NCAA', 4, false, " + q(src) + ", now(), 10 FROM world_countries WHERE slug = 'united-states' "
           "ON CONFLICT (slug) DO UPDATE SET top_level = 4, affiliated = false, source_url = EXCLUDED.source_url, fetched_at = now();",
           "DELETE FROM world_pyramid_leagues WHERE pyramid_id = (SELECT id FROM world_pyramids WHERE slug = 'usa-ncaa');"]
    for tier, confs in tiers:
        for i, (name, n) in enumerate(sorted(confs.items())):
            div = 'Division ' + 'I' * tier
            out.append("INSERT INTO world_pyramid_leagues (pyramid_id, gender, tier, name, wiki_title, group_name, team_count, sort_order) "
                       f"SELECT id, 'men', {tier}, {q(name)}, {q(None if name == 'Independents' else name)}, {q(div)}, {n}, {i} FROM world_pyramids WHERE slug = 'usa-ncaa';")
        print(f'-- Division {"I" * tier}: {len(confs)} conferences, {sum(confs.values())} schools', file=sys.stderr)
    out.append('COMMIT;')
    print('\n'.join(out))

if __name__ == '__main__':
    main()
