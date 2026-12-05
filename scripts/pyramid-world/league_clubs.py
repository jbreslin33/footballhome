#!/usr/bin/env python3
"""Every league's own clubs, division by division, from each league's Wikipedia article — any country (mig 5271;
owner 12/02 "we should show all league title and clubs no short cuts" · "we want whole pyramid … it goes prob 25
levels" · "treat all countries as 1st class citienzes. lets get them all").

For every league row (world_pyramid_leagues) its article = wiki_title, else the longest leading part of its name that
is a Wikipedia page ("Aylesbury and District League Premier Division" → Aylesbury and District League). Rows sharing
an article are one league's divisions. In the article, every wikitable with a Club / Team column under a heading that
isn't history (titles, champions, seasons, sponsors …) is a division's member list:
  - matched to a division row by its heading ("Division One (Allerton Cup)" ↔ "Anglian Combination Division One";
    number words = digits), or the only table to the only row;
  - a table no row matches = a division we didn't have: placed by the article's order, one level down each time the
    division's name (regions aside: North/South, A/B …) changes, anchored on the matched ones — that's how the
    pyramid reaches the levels the league-system articles only sample. New rows carry source_url = the article.
Each table's clubs → world_pyramid_clubs (level = its division's tier, source_url = the article). A club already
listed (the country's club list, clubs.py) is left as it is.
Reads the DB, prints SQL. NCAA Division III: each conference's member schools (Institution column).
Usage: league_clubs.py [--only <pyramid slug>,…] | psql …   (run.sh: after clubs.py)
"""
import collections, os, re, subprocess, sys, urllib.parse
from bs4 import BeautifulSoup
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from load import q
from deepen import grid, clean
import wiki

ENGINE = 'podman' if subprocess.run(['sh', '-c', 'command -v podman'], capture_output=True).returncode == 0 else 'docker'

def db(sql):
    r = subprocess.run(['sudo', ENGINE, 'exec', '-i', 'footballhome_db', 'psql', '-U', 'footballhome_user', '-d',
                        'footballhome', '-AtF', '\t', '-c', sql], capture_output=True, text=True, stdin=subprocess.DEVNULL, check=True)
    return [l.split('\t') for l in r.stdout.splitlines() if l]

NUM = {'one': '1', 'two': '2', 'three': '3', 'four': '4', 'five': '5', 'six': '6', 'seven': '7', 'eight': '8',
       'nine': '9', 'ten': '10', 'eleven': '11', 'twelve': '12', 'first': '1', 'second': '2', 'third': '3',
       'fourth': '4', 'fifth': '5', 'sixth': '6', 'seventh': '7', 'eighth': '8', 'ninth': '9', 'tenth': '10',
       '1st': '1', '2nd': '2', '3rd': '3', '4th': '4', '5th': '5', '6th': '6', '7th': '7', '8th': '8', 'i': '1',
       'ii': '2', 'iii': '3', 'iv': '4', 'v': '5', 'premiership': 'premier', 'prem': 'premier'}
DROP = {'division', 'div', 'divn', 'league', 'football', 'association', 'the', 'and', 'of', 'fc', 'afc', 'soccer', 'district', 'section'}
REGION = {'north', 'south', 'east', 'west', 'central', 'northern', 'southern', 'eastern', 'western', 'northeast',
          'northwest', 'southeast', 'southwest', 'a', 'b', 'c', 'd', 'e', 'f', 'group', 'mid'}

def words(t):
    t = re.sub(r'\([^)]*\)', ' ', (t or '').lower().replace('&', ' and '))
    return [NUM.get(w, w) for w in re.findall(r'[a-z0-9]+', t)]

def norm(t, base=()):
    ws = [w for w in words(t) if w not in DROP]
    b = [w for w in words(' '.join(base)) if w not in DROP]
    if b and ws[:len(b)] == b: ws = ws[len(b):]
    return ' '.join(ws)

def step(label):
    """The division's level key: its name without regions ('3 north' → '3')."""
    return ' '.join(w for w in label.split() if w not in REGION)

CLUBCOL = re.compile(r'^(club|clubs|team|teams|club name|team name|name|member clubs?|institution|school|university|college)$', re.I)
BADHEAD = re.compile(r'season|winner|champion|runner|year|period|sponsor|titles|seasons|record|'
                     r'office|tenure|born|nationality|role|appointed|'
                     r'gold|silver|bronze|participation|^seas|^ssn|^s$|league wins', re.I)   # people; all-time / medal tables   # people, not clubs
BADSECT = re.compile(r'champion|winner|title|histor|former|sponsor|record|honour|statistic|season|attendance|'
                     r'stadi|venue|ground|cup final|top scorer|award|kit|broadcast|founding|defunct|past|previous|'
                     r'see also|reference|youth|reserve|veteran|vets|under[- ]?\d|u\d\d|financ|accounts|wage|no longer|disband|futsal|'
                     r'walking|small[- ]sided|sunday|associate|affiliate|future|facilit|sports$|grade|expansion|proposed|'
                     r'corporate|office|chair|executive|president|personnel|staff|management|governance|board|owner|'
                     r'manager|coach|player|referee|official|leadership|medal|placing|all[- ]time|cities|appearance|participat|ranking|performance', re.I)   # owner 12/02 "lol why is Anthony fry in premier league"
GENERIC = re.compile(r'^(current )?(member )?(clubs?|teams?|members?|participants?|current season|constitution|'
                     r'league structure|structure|divisions?)$', re.I)

def tables(html, gender='men'):
    """[(division label, [(club, wiki)])] in article order."""
    soup = BeautifulSoup(html, 'html.parser')
    out = []
    for tb in soup.find_all('table'):
        if 'wikitable' not in (tb.get('class') or []): continue
        g = grid(tb)
        if len(g) < 4: continue
        head = [c['t'] for c in g[0]]
        ci = next((i for i, h in enumerate(head) if CLUBCOL.match(re.sub(r'\[.*?\]', '', h).strip())), None)
        if ci is None or any(BADHEAD.search(h) and not re.match(r'(first|joined|joining|founded)\b', h, re.I) for h in head): continue
        # its own heading, then the section it sits in (a higher heading) — not the sibling section before it
        hn = tb.find_previous(['h2', 'h3', 'h4'])
        hs = [hn.get_text(' ')] if hn else []
        if hn and hn.name != 'h2':
            up = hn.find_previous(['h2'] if hn.name == 'h3' else ['h2', 'h3'])
            if up: hs.append(up.get_text(' '))
        near = re.sub(r'\s*\[\s*edit\s*\]', '', hs[0]).strip() if hs else ''
        if any(BADSECT.search(re.sub(r'\([^)]*\)', '', h)) or re.search(r'no longer|defunct|disbanded', h, re.I) for h in hs[:2]): continue
        if gender == 'men' and any(re.search(r'women|ladies|girls', h, re.I) for h in hs[:2]): continue
        cap = tb.find('caption')
        label = clean(cap.get_text(' ')) if cap else near
        label = re.sub(r'\b(19|20)\d\d\s*[–-]\s*\d{2,4}\b', '', label).strip(' :–-')
        if label and BADSECT.search(re.sub(r'\([^)]*\)', '', label)): continue   # a caption can say it too ("Future … teams")
        if GENERIC.match(label): label = ''
        clubs, seen = [], set()
        for r in g[1:]:
            if len(r) <= ci: continue
            c = r[ci]
            name = re.sub(r'\s*\((?:[^)]*\b(?:withdrew|expelled|resigned|folded|relegated|promoted|new|R|P|N)\b[^)]*)\)$', '', c['t']).strip(' *†‡§¤')
            name = re.sub(r'\s*\[.*?\]', '', name).strip()
            if not name or len(name) > 60 or name in seen or re.match(r'^(club|team|total|\d+)$', name, re.I): continue
            seen.add(name)
            link = next((l for l in c['links'] if not re.search(r'^file:|redlink', l, re.I)), None)
            clubs.append((name, link))
        if len(clubs) >= 3: out.append((label, clubs))
    return out

GUESS_GENERIC = re.compile(r'^((serie|série|division|divisão|liga|league|group|grupo|premier|first|second|third|fourth|primera|'
                           r'segunda|tercera|regional|national|super|championship|conference)\b\W*){1,2}(\w{1,3}|one|two|three|four|'
                           r'north|south|east|west|league|division|liga)?$', re.I)
WOMENWORD = re.compile(r'women|femin|ladies|girls|frauen|femen|damallsvenskan|dam', re.I)

def candidates(name):
    """The article a league row probably sits in: its name, then shorter and shorter leading parts (≥ 2 words)."""
    ws = name.split()
    return [' '.join(ws[:n]) for n in range(len(ws), 1, -1)]

def main():
    args = sys.argv[1:]
    only = set(args[args.index('--only') + 1].split(',')) if '--only' in args else None
    rows = db("SELECT l.id, p.slug, p.id, l.gender, l.tier, l.name, coalesce(l.wiki_title, ''), coalesce(l.source_url, '') "
              "FROM world_pyramid_leagues l JOIN world_pyramids p ON p.id = l.pyramid_id "
              "WHERE p.slug !~ '^usa-ncaa' OR l.tier = 3 ORDER BY p.slug, l.gender, l.tier, l.sort_order")   # NCAA D1/D2 schools: ncaa.py
    # every article some league links on purpose, by pyramid: a name guess in another pyramid is not its page
    linked = collections.defaultdict(set)
    for r in rows:
        if r[6]: linked[re.sub(r'#.*$', '', r[6])].add(r[1])
    rows = [dict(id=int(r[0]), pyr=r[1], pid=int(r[2]), g=r[3], tier=int(r[4]), name=r[5], wiki=r[6] or None, src=r[7] or None)
            for r in rows if not only or r[1] in only]
    # rows added by an earlier run of this script are rebuilt, not read as anchors
    added = {r['id'] for r in rows if r['src'] and '/wiki/' in r['src'] and not re.search(r'league_system|List_of', r['src'])}
    base_rows = [r for r in rows if r['id'] not in added]
    # resolve articles for rows without one
    need = [r for r in base_rows if not r['wiki']]
    ex = wiki.existing([c for r in need for c in candidates(r['name'])] + [re.sub(r'#.*$', '', r['wiki']) for r in base_rows if r['wiki']])
    for r in base_rows:   # every article by the page it lands on, so a redirect's spelling is the same league
        if r['wiki']:
            r['wiki'] = ex.get(re.sub(r'#.*$', '', r['wiki']))
        else:   # a guess from the name: not a generic name ("Serie C", "Division One"), not another country's league's page
            guess = next((c for c in candidates(r['name']) if c in ex), None)
            land = ex.get(guess) if guess else None
            if land and (GUESS_GENERIC.match(guess) or (linked.get(land) or linked.get(guess) or set()) - {r['pyr']}): land = None
            r['wiki'] = land
    groups = collections.OrderedDict()
    for r in base_rows:
        if r['wiki']: groups.setdefault((r['pid'], r['pyr'], r['g'], re.sub(r'#.*$', '', r['wiki'])), []).append(r)
    # a row whose page is the country's league-system article or a "List of …" page (Denmark's men's row → "Danish
    # football league system"): those are deepen.py's / clubs.py's; reading one here deleted every row they wrote (12/03)
    for k in [k for k in groups if re.search(r'league[ _]system|^List[ _]of', k[3])]:
        del groups[k]
    # a women's row linked to the men's league's page (Italy's women's Serie C → "Serie C") would list the men's clubs
    men_arts = {(k[0], k[3]) for k in groups if k[2] == 'men'}
    for k in [k for k in groups if k[2] == 'women' and (k[0], k[3]) in men_arts and not WOMENWORD.search(k[3])]:
        del groups[k]
    out = ['BEGIN;']
    # everything an earlier run added for these pyramids goes first (a group no longer read leaves nothing behind);
    # the league-system / club-list rows (deepen.py, clubs.py, ncaa.py) stay
    for pid in sorted({r['pid'] for r in rows}):
        for t in ('world_pyramid_clubs', 'world_pyramid_leagues'):
            out.append(f"DELETE FROM {t} WHERE pyramid_id = {pid} AND source_url ~ '/wiki/' AND source_url !~ '(league_system|List_of)' AND source_url !~ '/wiki/(19|20)[0-9]{{2}}';")   # season_clubs.py's
    stats = collections.Counter()
    for gi, ((pid, pyr, g, art), rs) in enumerate(groups.items()):
        print(f'[{gi + 1}/{len(groups)}] {pyr} {art}', file=sys.stderr)
        h = wiki.html(art)
        if not h: continue
        ts = tables(h, g)
        src = 'https://en.wikipedia.org/wiki/' + urllib.parse.quote(art.replace(' ', '_'))
        out.append(f"DELETE FROM world_pyramid_clubs WHERE pyramid_id = {pid} AND gender = {q(g)} AND source_url = {q(src)};")
        out.append(f"DELETE FROM world_pyramid_leagues WHERE pyramid_id = {pid} AND gender = {q(g)} AND source_url = {q(src)};")
        if not ts: continue
        base = re.sub(r'\s*\([^)]*\)$', '', art)
        labels = [norm(t[0], [base]) for t in ts]
        rlab = {r['id']: norm(r['name'], [base]) for r in rs}
        match = {}   # table index → row
        for i, lab in enumerate(labels):
            hit = [r for r in rs if rlab[r['id']] == lab and r['id'] not in {m['id'] for m in match.values()}]
            if hit: match[i] = hit[0]
        if not match and len(rs) == 1 and (len(ts) == 1 or rlab[rs[0]['id']] == ''):
            match[0] = rs[0]
        # the league's own row ("United Women's Soccer") beside matched divisions ("… 2" ↔ "League Two"): the article's
        # first table above them ("League One")
        own = [r for r in rs if rlab[r['id']] == '' and r['id'] not in {m['id'] for m in match.values()}]
        if own and match and min(match) > 0 and all(r['tier'] > own[0]['tier'] for r in match.values()):
            match[0] = own[0]
        if not match: stats['unanchored'] += 1; continue
        # place the tables no row matched: rank = how many level changes down the article's order
        rank, ranks, prev = 0, [], None
        for lab in labels:
            if prev is not None and step(lab) != prev: rank += 1
            ranks.append(rank); prev = step(lab)
        i0 = min(match); off = match[i0]['tier'] - ranks[i0]
        tiers = {}
        for i, (lab, clubs) in enumerate(ts):
            if i in match:
                r = match[i]; tiers[i] = (r['tier'], r['name'], False)
            elif pyr.startswith('usa-ncaa'):   # a conference is one table: its current members
                continue
            else:
                t = ranks[i] + off
                if t < 1 or t > 40: continue
                if any(t2 == t and n == f'{base} {ts[i][0]}'.strip() for t2, n, _ in tiers.values()): continue
                tiers[i] = (t, f'{base} {ts[i][0]}'.strip() if ts[i][0] else base, True)
        for i, (t, name, new) in tiers.items():
            if new:
                out.append(f"INSERT INTO world_pyramid_leagues (pyramid_id, gender, tier, name, wiki_title, source_url, sort_order, team_count) "
                           f"VALUES ({pid}, {q(g)}, {t}, {q(name)}, {q(art)}, {q(src)}, 20000 + {gi * 50 + i}, {len(ts[i][1])}) "
                           f"ON CONFLICT (pyramid_id, gender, tier, name) DO NOTHING;")
                stats['new divisions'] += 1
            lid = f"(SELECT id FROM world_pyramid_leagues WHERE pyramid_id = {pid} AND gender = {q(g)} AND tier = {t} AND name = {q(name)})"
            for k, (club, link) in enumerate(ts[i][1]):
                out.append(f"INSERT INTO world_pyramid_clubs (pyramid_id, gender, name, wiki_title, league_id, league_text, level, source_url, sort_order) "
                           f"SELECT {pid}, {q(g)}, {q(club)}, {q(link)}, {lid}, {q(name)}, {t}, {q(src)}, {k} "
                           # the same club already in that league under a longer or shorter name ("Milton Keynes" / "… Dons")
                           f"WHERE NOT EXISTS (SELECT 1 FROM world_pyramid_clubs o WHERE o.pyramid_id = {pid} AND o.gender = {q(g)} "
                           f"AND o.league_id = {lid} AND o.source_url IS DISTINCT FROM {q(src)} "
                           f"AND (lower(o.name) LIKE lower({q(club)}) || ' %' OR lower({q(club)}) LIKE lower(o.name) || ' %')) "
                           f"ON CONFLICT (pyramid_id, gender, name) DO NOTHING;")
                stats['clubs'] += 1
        stats['leagues read'] += 1
    out.append('COMMIT;')
    print('\n'.join(out))
    print('-- ' + ', '.join(f'{k}: {v}' for k, v in stats.items()), file=sys.stderr)

if __name__ == '__main__':
    main()
