#!/usr/bin/env python3
"""The USA's women's pyramid (mig 5276; owner 12/02 "we also yes need womens pyramind … on another face of the
pyramid or its own"): a side of the USA soccer pyramid, as the NCAA is.

From Wikipedia "United States soccer league system", section Women's leagues:
  - Professional leagues table (Division | League | … | First season): Division I → level 1, II → 2. A league whose
    first season hasn't come yet (pending sanctioning, a later year) is left out until it kicks off.
  - Semi-professional and amateur table: its rows of leagues, top first, from level 4 down — the level the men's
    national amateur leagues (the APSL, NPSL, UPSL …) stand on, so the two sides line up.
Each league's clubs then come from its own article (league_clubs.py). Prints SQL (replaces the usa-women leagues).

Since mig 5293 (owner 12/02 "we need for usa 3 womens pyramins lol right? nwsl, usl, and wpsl pro?" · "so we prob should
not have men and women on same pyranid ever"): one pyramid per organisation, as the men's MLS / USL / APSL …:
usa-women-nwsl, usa-women-usl, usa-women-wpsl, usa-women-uws (ORGS). A league not started yet (pending sanctioning,
a later first season) is kept, its name carrying the first-season cell ("WPSL Pro (2027, pending sanctioning)").
"""
import datetime, os, re, sys
from bs4 import BeautifulSoup
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from load import q
from deepen import grid
import wiki

ORGS = [('usa-women-nwsl', 'NWSL', r"^(National Women's Soccer League|NWSL)"),
        ('usa-women-usl', 'USL', r'^USL'),
        ('usa-women-wpsl', 'WPSL', r"^(WPSL|Women's Premier Soccer League)"),
        ('usa-women-uws', 'UWS', r"^United Women's Soccer")]
ROMAN = {'I': 1, 'II': 2, 'III': 3, 'IV': 4}

def main():
    soup = BeautifulSoup(wiki.html('United States soccer league system'), 'html.parser')
    start = next(h for h in soup.find_all('h2') if h.get_text(' ', strip=True).startswith("Women's leagues"))
    leagues, year = [], datetime.date.today().year   # (tier, name, wiki, teams)
    for tb in start.find_all_next('table'):
        h2 = tb.find_previous('h2')
        if h2 is not start: break
        if 'wikitable' not in (tb.get('class') or []): continue
        g = grid(tb)
        head = [c['t'] for c in g[0]]
        if head[:2] == ['Division', 'League']:
            fs = head.index('First season') if 'First season' in head else None
            ti = head.index('Teams') if 'Teams' in head else None
            for r in g[1:]:
                first = re.match(r'\d{4}', r[fs]['t']) if fs is not None else None
                name = re.sub(r'\s*\(.*?\)', '', r[1]['t']).strip()
                if fs is not None and (not first or int(first.group()) > year):   # not started yet: say when
                    name += ' (' + re.sub(r'\s*\(\s*', ', ', r[fs]['t']).replace(')', '').strip(' ,') + ')'
                teams = re.match(r'\d+', r[ti]['t']) if ti is not None else None
                leagues.append((ROMAN.get(r[0]['t'].strip(), 1), name, (r[1]['links'] or [None])[0], int(teams.group()) if teams else None))
        elif 'amateur' in ' '.join(head).lower() or 'usasa' in ' '.join(c['t'] for c in (g[1] if len(g) > 1 else [])).lower():
            tier = 4
            for r in g:
                seen, got = set(), False
                for c in r:
                    if id(c) in seen: continue
                    seen.add(id(c))
                    m = re.match(r"(.+?)\s*(\(([A-Z0-9]+)\))?\s*(\d+)\s*clubs", c['t'])
                    if not m: continue
                    if any(l[1] == m.group(1).strip() for l in leagues): continue   # spans rows: its first row
                    leagues.append((tier, m.group(1).strip(), (c['links'] or [None])[0], int(m.group(4))))
                    got = True
                if got: tier += 1
    out = ['BEGIN;', "DELETE FROM world_pyramids WHERE slug = 'usa-women';"]
    for i, (slug, name, pat) in enumerate(ORGS):
        mine = [l for l in leagues if re.search(pat, l[1])]
        out += [
           "INSERT INTO world_pyramids (country_id, slug, name, top_level, affiliated, source_url, fetched_at, sort_order) "
           f"SELECT id, {q(slug)}, {q(name)}, 1, true, 'https://en.wikipedia.org/wiki/United_States_soccer_league_system', now(), {20 + i} "
           "FROM world_countries WHERE slug = 'united-states' ON CONFLICT (slug) DO UPDATE SET name = EXCLUDED.name, fetched_at = now();",
           f"DELETE FROM world_pyramid_leagues WHERE pyramid_id = (SELECT id FROM world_pyramids WHERE slug = {q(slug)});"]
        for k, (tier, lname, link, teams) in enumerate(mine):
            out.append("INSERT INTO world_pyramid_leagues (pyramid_id, gender, tier, name, wiki_title, team_count, sort_order) "
                       f"SELECT id, 'women', {tier}, {q(lname)}, {q(link)}, {q(teams)}, {k} FROM world_pyramids WHERE slug = {q(slug)} "
                       "ON CONFLICT DO NOTHING;")
            print(f'-- {name} level {tier}: {lname} ({teams})', file=sys.stderr)
    left = [l[1] for l in leagues if not any(re.search(p, l[1]) for _, _, p in ORGS)]
    if left: print(f'-- in no organisation: {left}', file=sys.stderr)
    out.append('COMMIT;')
    print('\n'.join(out))

if __name__ == '__main__':
    main()
