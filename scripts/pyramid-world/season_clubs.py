#!/usr/bin/env python3
"""Every league's CURRENT clubs, from its current-season Wikipedia article — any country (owner 12/03 "we should be
going through each counrty and filling out clubs into pyramind").

A league's own article often keeps only history (champions, seasons), so league_clubs.py finds nothing for most top
flights (La Liga, 2. Bundesliga …). The season article ("2026–27 La Liga", "2026 Campeonato Brasileiro Série A") has
the same shape everywhere: a Teams section with a "Stadiums and locations" table (Team | Location | Stadium …) and a
League table (Pos | Team | Pld …), once per group when the league plays in groups.

For every league row (world_pyramid_leagues, USA pyramids aside: their own scripts) with an article (wiki_title, else
the name guess league_clubs.py makes) that only that row uses in its pyramid:
  - season article = the first of "2026–27 X", "2026 X", "2025–26 X", "2025 X" (X = the article minus any
    "(…)") that exists, links back to the league's article, and has member tables;
  - member table = a wikitable with a Team/Club column and a place column (Location, City, Stadium …) or a standings
    shape (Pos + Pld), no Player/Group column; one per heading (the first), headings like "Stadiums and locations" /
    "League table" stand for the section above them;
  - one group → its clubs are the row's; several ("Group 1" … / "Regionalliga Nord" …) → a division row per group at
    the same tier (group_name = the heading). The bare row stays (a rerun reads it again); the page hides an empty
    table whose name starts another table's on its level.
Clubs: a club already in the pyramid (same page, else same name) moves to the season's league — the season is the
latest word; otherwise it is added. source_url = the season article. Rerun replaces what an earlier run wrote.
Reads the DB, prints SQL. Usage: season_clubs.py [--only <slug>,…] | psql …   (run.sh: after league_clubs.py)
"""
import collections, os, re, sys, urllib.parse
from bs4 import BeautifulSoup
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from load import q
from deepen import grid, clean
from league_clubs import db, candidates, GUESS_GENERIC
import wiki

YEARS = ('2026–27', '2026', '2025–26', '2025')
SEASON_SRC = r'/wiki/(19|20)[0-9]{2}'   # what this script writes (league_clubs.py leaves these alone)

TEAMCOL = re.compile(r'^(team|club|clubs|teams|club name|team name)$', re.I)
PLACECOL = re.compile(r'location|city|town|home|stadium|ground|venue|province|region|state|district|municipality|county', re.I)
NOTMEMBER = re.compile(r'player|manager|coach|outgoing|incoming|grp|^group$|scorer|goals|captain|kit|sponsor|'
                       r'date|round|result|aggregate|agg|1st leg|winner|runner', re.I)
GENERICHEAD = re.compile(r'^(teams?|clubs?|participants?|participating (teams|clubs)|stadiums?( and locations?)?|'
                         r'locations?|venues?|league tables?|(final |overall )?standings|table|members?|'
                         r'team changes|teams? and (stadiums|locations|venues)|personnel.*|overview|format|'
                         r'regular season|first stage|first phase|stadia( and locations?)?|clubs? and stadiums|'
                         r'map|locations? of (the )?teams)$', re.I)
BADHEAD = re.compile(r'result|positions? by round|play-?off|relegation|promotion|top scor|statistic|award|'
                     r'discipline|attendance|hat-?trick|transfer|squad|foreign|managerial|coaching|kit|'
                     r'number of teams|ranking of|comparison|second stage|championship round|final stage|knockout', re.I)

def head_text(h):
    return clean(re.sub(r'\s*\[\s*edit\s*\]', '', h.get_text(' '))).strip()

def label_of(tb):
    """The table's group: its nearest heading, or the section above when that heading is generic ('' = whole league).
    None = a section that isn't members (results, play-offs …)."""
    h = tb.find_previous(['h2', 'h3', 'h4'])
    while h is not None:
        t = re.sub(r'\b(19|20)\d\d(\s*[–-]\s*\d{2,4})?\b', '', head_text(h)).strip(' :–-')
        if BADHEAD.search(t): return None
        if t and not GENERICHEAD.match(t): return t
        if h.name == 'h2': return ''
        h = h.find_previous(['h2'] if h.name == 'h3' else ['h2', 'h3'])
    return ''

def members(html):
    """{group label: [(club, page)]} in article order, the first member table per label."""
    soup = BeautifulSoup(html, 'html.parser')
    out = collections.OrderedDict()
    for tb in soup.find_all('table'):
        if 'wikitable' not in (tb.get('class') or []): continue
        g = grid(tb)
        if len(g) < 4: continue
        head = [re.sub(r'\[.*?\]|\bv\s*t\s*e\b', '', c['t']).strip() for c in g[0]]
        ti = next((i for i, h in enumerate(head) if TEAMCOL.match(h)), None)
        if ti is None or any(NOTMEMBER.search(h) for h in head): continue
        standings = any(re.match(r'^pos', h, re.I) for h in head) and any(re.match(r'^(pld|p|gp|mp)$', h, re.I) for h in head)
        if not standings and not any(PLACECOL.search(h) for i, h in enumerate(head) if i != ti): continue
        lab = label_of(tb)
        if lab is None or lab in out: continue
        clubs, seen = [], set()
        for r in g[1:]:
            if len(r) <= ti: continue
            c = r[ti]
            if c is r[0] and len(r) > 1 and all(x is c for x in r): continue   # a full-width note row
            name = re.sub(r'\s*\((?:[A-Z]|[A-Z], ?[A-Z]|C|Q|R|P|N|O|X|T|H|E)(?:, ?[A-Z])*\)\s*$', '', c['t'])
            name = re.sub(r'\s*\[.*?\]', '', name).strip(' *†‡§¤')
            if not name or len(name) > 60 or name in seen or re.match(r'^(team|club|total|\d+|tbd|tba|n/?a)$', name, re.I): continue
            seen.add(name)
            link = next((l for l in c['links'] if not re.search(r'^file:|redlink|cite_note|#', l, re.I)), None)
            clubs.append((name, link))
        if 4 <= len(clubs) <= 40: out[lab] = clubs
    # an all-teams table beside the groups' own tables lists them twice
    if '' in out and len(out) > 2: del out['']
    return out

WOMEN = re.compile(r'women|woman|femin|f[eé]min|ladies|girls|frauen|femen|damallsvenskan|\bdam|\bliga f\b|wsl\b|nwsl|\(w\)', re.I)

def links_to(html, titles):
    hs = {urllib.parse.unquote(m).replace('_', ' ') for m in re.findall(r'href="/wiki/([^"#?]+)', html)}
    return bool(hs & set(titles))

def main():
    args = sys.argv[1:]
    only = set(args[args.index('--only') + 1].split(',')) if '--only' in args else None
    rows = db("SELECT l.id, p.slug, p.id, l.gender, l.tier, l.name, coalesce(l.wiki_title, ''), l.sort_order "
              "FROM world_pyramid_leagues l JOIN world_pyramids p ON p.id = l.pyramid_id "
              f"WHERE p.slug !~ '^usa' AND coalesce(l.source_url, '') !~ '{SEASON_SRC}' ORDER BY p.slug, l.gender, l.tier, l.sort_order")
    rows = [dict(id=int(r[0]), pyr=r[1], pid=int(r[2]), g=r[3], tier=int(r[4]), name=r[5], wiki=r[6] or None, so=int(r[7]))
            for r in rows if not only or r[1] in only]
    need = [r for r in rows if not r['wiki']]
    ex = wiki.existing([c for r in need for c in candidates(r['name'])] + [re.sub(r'#.*$', '', r['wiki']) for r in rows if r['wiki']])
    for r in rows:
        if r['wiki']: r['wiki'] = ex.get(re.sub(r'#.*$', '', r['wiki']))
        else:
            guess = next((c for c in candidates(r['name']) if c in ex and not GUESS_GENERIC.match(c)), None)
            r['wiki'] = ex.get(guess) if guess else None
    # an article several rows of one pyramid share (Germany's Landesliga at tiers 6–8) says nothing about one tier
    uses = collections.Counter((r['pid'], r['g'], r['wiki']) for r in rows if r['wiki'])
    todo = [r for r in rows if r['wiki'] and uses[(r['pid'], r['g'], r['wiki'])] == 1]
    # "2026–27 X" with the article's "(Bulgaria)"-style tail kept, else dropped (season pages do either)
    seasons = wiki.existing([f'{y} {t}' for r in todo for y in YEARS for t in dict.fromkeys((r['wiki'], re.sub(r'\s*\([^)]*\)$', '', r['wiki'])))])

    out = ['BEGIN;']
    for pid in sorted({r['pid'] for r in rows}):   # what an earlier run wrote for these pyramids
        out.append(f"UPDATE world_pyramid_clubs SET league_id = NULL WHERE pyramid_id = {pid} AND source_url ~ '{SEASON_SRC}';")
        out.append(f"DELETE FROM world_pyramid_leagues WHERE pyramid_id = {pid} AND source_url ~ '{SEASON_SRC}';")
        out.append(f"DELETE FROM world_pyramid_clubs WHERE pyramid_id = {pid} AND source_url ~ '{SEASON_SRC}';")
    stats = collections.Counter()
    for n, r in enumerate(todo):
        base = re.sub(r'\s*\([^)]*\)$', '', r['wiki'])
        got = None
        for y, t in ((y, t) for y in YEARS for t in dict.fromkeys((r['wiki'], base))):
            art = seasons.get(f'{y} {t}')
            if not art: continue
            if bool(WOMEN.search(art)) != (r['g'] == 'women'): continue   # a women's row on the men's league's page, or the reverse
            h = wiki.html(art)
            if not h or not links_to(h, {r['wiki'], base, r['name']}): continue
            ms = members(h)
            if ms: got = (art, ms); break
        print(f'[{n + 1}/{len(todo)}] {r["pyr"]} {r["name"]}: ' + (f'{got[0]} {sum(len(v) for v in got[1].values())} clubs / {len(got[1])} groups' if got else '—'), file=sys.stderr)
        if not got: stats['no season'] += 1; continue
        art, ms = got
        src = 'https://en.wikipedia.org/wiki/' + urllib.parse.quote(art.replace(' ', '_'))
        g = q(r['g'])
        divs = []
        if len(ms) == 1:
            divs.append((f"(SELECT {r['id']})", r['name'], next(iter(ms.values()))))
        else:
            for k, (lab, clubs) in enumerate(ms.items()):
                name = lab if base.lower() in lab.lower() or r['name'].lower() in lab.lower() else f"{r['name']} {lab}"
                out.append(f"INSERT INTO world_pyramid_leagues (pyramid_id, gender, tier, name, wiki_title, group_name, source_url, sort_order, team_count) "
                           f"VALUES ({r['pid']}, {g}, {r['tier']}, {q(name)}, {q(art)}, {q(lab)}, {q(src)}, {r['so']} * 100 + {k + 1}, {len(clubs)}) "
                           f"ON CONFLICT (pyramid_id, gender, tier, name) DO UPDATE SET source_url = EXCLUDED.source_url, team_count = EXCLUDED.team_count;")
                divs.append((f"(SELECT id FROM world_pyramid_leagues WHERE pyramid_id = {r['pid']} AND gender = {g} AND tier = {r['tier']} AND name = {q(name)})", name, clubs))
            stats['groups'] += len(ms)
        for lid, lname, clubs in divs:
            for k, (club, link) in enumerate(clubs):
                set_ = f"league_id = {lid}, league_text = {q(lname)}, level = {r['tier']}, source_url = {q(src)}, sort_order = {k}"
                # the same club already listed (same page, else same name): moves to the season's league
                if link:
                    out.append(f"UPDATE world_pyramid_clubs SET {set_} WHERE pyramid_id = {r['pid']} AND gender = {g} AND wiki_title = {q(link)} "
                               f"AND coalesce(source_url, '') !~ '{SEASON_SRC}' AND NOT EXISTS (SELECT 1 FROM world_pyramid_clubs o WHERE o.pyramid_id = {r['pid']} "
                               f"AND o.gender = {g} AND o.name = {q(club)} AND o.wiki_title IS DISTINCT FROM {q(link)});")
                out.append(f"INSERT INTO world_pyramid_clubs (pyramid_id, gender, name, wiki_title, league_id, league_text, level, source_url, sort_order) "
                           f"SELECT {r['pid']}, {g}, {q(club)}, {q(link)}, {lid}, {q(lname)}, {r['tier']}, {q(src)}, {k} "
                           f"WHERE NOT EXISTS (SELECT 1 FROM world_pyramid_clubs o WHERE o.pyramid_id = {r['pid']} AND o.gender = {g} "
                           f"AND o.source_url ~ '{SEASON_SRC}' AND (o.name = {q(club)} OR (o.wiki_title IS NOT NULL AND o.wiki_title = {q(link)}))) "
                           f"ON CONFLICT (pyramid_id, gender, name) DO UPDATE SET {set_} "
                           f"WHERE world_pyramid_clubs.source_url IS NULL OR world_pyramid_clubs.source_url !~ '{SEASON_SRC}';")
                stats['clubs'] += 1
        stats['leagues read'] += 1
    out.append('COMMIT;')
    print('\n'.join(out))
    print('-- ' + ', '.join(f'{k}: {v}' for k, v in stats.items()), file=sys.stderr)

if __name__ == '__main__':
    main()
