#!/usr/bin/env python3
"""Deeper levels for the world pyramids (mig 5260, to do 143): each country's own Wikipedia "<X> football league
system" article, read after load.py.

Most of those articles hold a "Level | League(s)/Division(s)" table (rowspans and colspans for regional splits; the
women's system in its own section or its own article). Every table whose first column is a level number and whose
header says Level / Tier / Step is read into {gender: {level: [(league, wiki title, teams)]}}.

Merge: for a country and gender, if the article has more levels than the competitions list (rows with source_url
NULL), each level the article covers is replaced by the article's leagues (source_url = the article); levels it skips
keep the list's rows (England's main table stops at level 4 and its examples restart at 12). Rerunnable.
Usage: deepen.py [--cache DIR] | psql …   (scripts/pyramid-world/run.sh runs load.py, ncaa.py, then this)
"""
import hashlib, json, os, re, sys, time, urllib.error, urllib.parse, urllib.request
from bs4 import BeautifulSoup
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from load import q, slug

UA = {'User-Agent': 'footballhome-pyramid/1.0 (generic client)'}

# article → (country as in world_countries, confederation if the competitions list lacks the country). Historical
# systems, a single league's page, the English National League System (steps 1–6 only) and the USA (the site's own
# pyramid) are left out.
ARTICLES = {
    'Algerian football league system': 'Algeria', 'Cameroonian football league system': 'Cameroon',
    'Ivorian football league system': 'Ivory Coast', 'Kenyan football league system': 'Kenya',
    'Moroccan football league system': 'Morocco', 'Nigerian football league system': 'Nigeria',
    'Swazi football league system': 'Eswatini', 'Bangladeshi football league system': 'Bangladesh',
    'Chinese football league system': 'China PR', 'Emirati football league system': ('United Arab Emirates', 'AFC'),
    'Indian football league system': 'India', 'Indonesian football league system': 'Indonesia',
    'Iranian football league system': 'Iran', 'Iraqi football league system': 'Iraq',
    'Japanese football league system': 'Japan', 'Jordanian football league system': 'Jordan',
    'South Korean football league system': 'South Korea', 'Lebanese football league system': 'Lebanon',
    'Malaysian football league system': 'Malaysia', 'Nepalese football league system': 'Nepal',
    'Pakistani football league system': 'Pakistan', 'Qatar football league system': 'Qatar',
    'Saudi football league system': 'Saudi Arabia', 'Tajik football league system': 'Tajikistan',
    'Thai football league system': 'Thailand', 'Timorese football league system': 'Timor-Leste',
    'Vietnamese football league system': 'Vietnam', 'Azerbaijani football league system': 'Azerbaijan',
    'Belgian football league system': 'Belgium', 'Bosnia and Herzegovina football league system': 'Bosnia and Herzegovina',
    'Bulgarian football league system': 'Bulgaria', 'Croatian football league system': 'Croatia',
    'Cypriot football league system': 'Cyprus', 'Czech Republic football league system': 'Czech Republic',
    'Danish football league system': 'Denmark', 'English football league system': 'England',
    "English women's football league system": 'England', 'Faroe Islands football league system': 'Faroe Islands',
    'Finnish football league system': 'Finland', 'French football league system': 'France',
    "French women's football league system": 'France', 'Georgian football league system': 'Georgia',
    'German football league system': 'Germany', 'Gibraltar football league system': 'Gibraltar',
    'Greek football league system': 'Greece', 'Hungarian football league system': 'Hungary',
    'Icelandic football league system': 'Iceland', 'Republic of Ireland football league system': 'Republic of Ireland',
    'Israeli football league system': 'Israel', 'Italian football league system': 'Italy',
    "Italian women's football league system": 'Italy', 'Latvian football league system': 'Latvia',
    'Luxembourg football league system': 'Luxembourg', 'Maltese football league system': 'Malta',
    'Montenegrin football league system': 'Montenegro', 'Dutch football league system': 'Netherlands',
    "Dutch women's football league system": 'Netherlands', 'Northern Ireland football league system': 'Northern Ireland',
    'Norwegian football league system': 'Norway', "Norwegian women's football league system": 'Norway',
    'Polish football league system': 'Poland', 'Portuguese football league system': 'Portugal',
    'Romanian football league system': 'Romania', 'Scottish football league system': 'Scotland',
    "Scottish women's football league system": 'Scotland', 'Serbian football league system': 'Serbia',
    'Spanish football league system': 'Spain', "Spanish women's football league system": 'Spain',
    'Swedish football league system': 'Sweden', "Swedish women's football league system": 'Sweden',
    'Swiss football league system': 'Switzerland', 'Turkish football league system': 'Turkey',
    'Ukrainian football league system': 'Ukraine', 'Welsh football league system': 'Wales',
    'Canadian soccer league system': ('Canada', 'CONCACAF'), 'Jamaican football league system': ('Jamaica', 'CONCACAF'),
    'Mexican football league system': 'Mexico', 'Puerto Rican football league system': 'Puerto Rico',
    'Trinidad and Tobago football league system': 'Trinidad and Tobago',
    'Australian soccer league system': 'Australia', 'New Zealand football league system': 'New Zealand',
    'Tuvaluan football league system': 'Tuvalu', 'Argentine football league system': 'Argentina',
    'Bolivian football league system': 'Bolivia', 'Brazilian football league system': 'Brazil',
    'Chilean football league system': 'Chile', 'Colombian football league system': 'Colombia',
    'Ecuadorian football league system': 'Ecuador', 'Paraguayan football league system': 'Paraguay',
    'Peruvian football league system': 'Peru', 'Uruguayan football league system': 'Uruguay',
    'Venezuelan football league system': 'Venezuela',
}

def fetch_html(page, cache=None):
    u = 'https://en.wikipedia.org/w/api.php?' + urllib.parse.urlencode(
        {'action': 'parse', 'page': page, 'prop': 'text', 'redirects': 1, 'format': 'json', 'formatversion': 2})
    cache = cache or os.environ.get('FH_WIKI_CACHE') or os.path.expanduser('~/.cache/fh-pyramid-wiki')   # always cached (12/03)
    f = os.path.join(cache, hashlib.sha1(u.encode()).hexdigest() + '.json')
    if f and os.path.exists(f): return json.load(open(f))['parse']['text']
    for _ in range(8):
        try:
            b = json.load(urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=60))
            if f: os.makedirs(cache, exist_ok=True); json.dump(b, open(f, 'w'))
            time.sleep(3)   # Wikipedia rate-limits bursts; slow is fine (owner 12/03)
            return b['parse']['text']
        except urllib.error.HTTPError as e:
            if e.code != 429: raise
            time.sleep(int(e.headers.get('retry-after') or 20) + 2)
    raise RuntimeError('rate limited: ' + page)

def clean(s):
    s = re.sub(r'\[\s*[^\]]{1,20}\]|\(page does not exist\)', '', s)
    return re.sub(r'\s+', ' ', s).strip()

def grid(tbl):
    """The table as rows of cells with rowspans/colspans spread out; a spread cell is the same dict object."""
    body = tbl.find('tbody', recursive=False) or tbl
    out, pend = [], {}
    for tr in body.find_all('tr', recursive=False):
        cells, row, c = iter(tr.find_all(['td', 'th'], recursive=False)), [], 0
        while True:
            if c in pend:
                v, left = pend[c]; row.append(v)
                if left <= 1: del pend[c]
                else: pend[c] = (v, left - 1)
                c += 1; continue
            td = next(cells, None)
            if td is None:
                if any(k > c for k in pend): row.append({'t': '', 'links': []}); c += 1; continue   # a gap before a spread cell
                break
            links = [a.get('title') for a in td.find_all('a') if a.get('title') and not a.get('href', '').startswith('#')
                     and 'redlink=1' not in a.get('href', '')]   # no page = no wiki title
            v = {'t': clean(td.get_text(' ')), 'links': links}
            num = lambda a: int(re.sub(r'\D', '', td.get(a, '1')) or 1)
            for _ in range(num('colspan')):
                row.append(v)
                if num('rowspan') > 1: pend[c] = (v, num('rowspan') - 1)
                c += 1
        out.append(row)
    return out

LEVEL = re.compile(r'^(?:level|tier|step)?\s*(\d{1,2})\s*(\+|[–-]\s*\d+)?\s*(\((step|level|tier)[^)]*\))?$', re.I)
STAT = re.compile(r'\s*(\(?\d+\s*(clubs|teams|groups|divisions|leagues)\b|\bas many as\b|\bup to\b|↑|↓|\bpromot|'
                  r'\brelegat|\s[–-](\s|$)|\(\s*\d|\d+ divisions? of\b|\bunlimited\b|\btbd\b|\s~|\(before \d).*$', re.I)
TEAMS = re.compile(r'(\d+)\s*(clubs|teams)\b', re.I)
JUNK = re.compile(r'^(\d+ divisions?|n/?a|—|-|none|no (league|competitions?)|vacant|tbd\b.*|\d+|group \w+|'
                  r'(semi-?)?professional|amateur|non-league|regional leagues?|multiple leagues)$', re.I)
WOMEN = re.compile(r"women|female|girls|ladies", re.I)
YEAR = re.compile(r'\b(18|19|20)\d\d\b')
SKIPLINK = re.compile(r'promotion and relegation|^file:|^help:|^template|wikipedia', re.I)
SKIPHEAD = re.compile(r'histor|former|until \d|\b1[89]\d\d\b|cup|youth|futsal|reserve|beach', re.I)

MANY = re.compile(r'(.+?)\s*[–-]?\s*\(?(\d+)\s*(?:clubs|teams)\)?\s*', re.I)

def leagues_of(cell):
    """[(name, wiki, teams)]: one league, or several when a cell lists them ("A – 16 clubs B – 9 clubs …")."""
    many = MANY.findall(cell['t'])
    if len(many) >= 3:
        links = [l for l in cell['links'] if not SKIPLINK.search(l)]
        out = []
        for name, n in many:
            name = re.sub(r'^[^()]*\)\s*', '', name)                          # "(All divisions run in parallel) …"
            name = re.sub(r'^.*\b(First|Second|Third|Fourth|Fifth|Sixth) Level\s+', '', name)   # a heading before the list
            name = re.sub(r'^\W*(\d+p,?\s*[\d–-]+r)?[\W\d]*', '', name).strip(' :;,~')   # "— 2p, 0–3r …"
            wiki = next((l for l in links if re.sub(r'\s*\([^)]*\)$', '', l).lower() in name.lower()), None)
            out.append((name, wiki, int(n) if int(n) < 1000 else None))
        return out
    return [league_of(cell)]

def league_of(cell):
    links = [l for l in cell['links'] if not SKIPLINK.search(l)]
    name = STAT.sub('', cell['t']).strip(' :;,~')
    link = re.sub(r'\s*\([^)]*\)$', '', links[0]) if links else ''
    if link and (not name or name.startswith('(') or len(name) > 70 or ' ' not in name):
        name = link
    elif link and name.lower().endswith(' ' + link.lower()):
        name = link   # a sponsor's word in front ("Brack Super League" → Super League; SQL then takes "Swiss Super League")
    teams = TEAMS.search(cell['t'])
    return name, (links[0] if links else None), (int(teams.group(1)) if teams and int(teams.group(1)) < 1000 else None)

def parse(html, women_article=False):
    soup = BeautifulSoup(html, 'html.parser')
    out = {'men': {}, 'women': {}}
    for tb in soup.find_all('table'):
        if 'wikitable' not in (tb.get('class') or []): continue
        h = tb.find_previous(['h2', 'h3', 'h4'])
        head = h.get_text(' ').lower() if h else ''
        if SKIPHEAD.search(head) and 'current' not in head: continue
        g = grid(tb)
        top = ' '.join(r[0]['t'] for r in g[:3] if r and not LEVEL.match(r[0]['t'])).lower()
        if not re.search(r'level|tier|step|pyramid', top): continue
        heads = {id(c): c['t'] for r in g[:3] if r and not LEVEL.match(r[0]['t']) for c in r[1:]}
        if sum(1 for t in heads.values() if YEAR.search(t)) >= 2: continue   # one column per era: a history table
        rows = [(LEVEL.match(r[0]['t']), r) for r in g if r]
        rows = [(m, r) for m, r in rows if m]
        lv = [int(m.group(1)) for m, _ in rows]
        if len(rows) < 2 or lv[0] > 12 or lv != sorted(lv): continue
        # a women's table: its section says so, or its top level is a women's league (India's sits under "Pyramid")
        gender = 'women' if women_article or WOMEN.search(head) or any(WOMEN.search(c['t']) for c in rows[0][1][1:]) else 'men'
        tiers = out[gender]
        for m, r in rows:
            seen = set()
            for c in r[1:]:
                if id(c) in seen or LEVEL.match(c['t']): continue
                seen.add(id(c))
                for name, wiki, teams in leagues_of(c):
                    if len(name) < 3 or JUNK.match(name) or name[0].islower() or 'TBD' in name or (gender == 'men' and WOMEN.search(name)): continue
                    here = tiers.setdefault(int(m.group(1)), [])
                    if name not in [x[0] for x in here]: here.append((name, wiki, teams))
    return out

def main():
    args = sys.argv[1:]
    cache = args[args.index('--cache') + 1] if '--cache' in args else None
    best = {}   # (country, gender) → (levels, article, confed)
    for art, who in ARTICLES.items():
        country, confed = who if isinstance(who, tuple) else (who, None)
        try: p = parse(fetch_html(art, cache), "women's" in art.lower())
        except Exception as e:
            print(f'-- {art}: {e}', file=sys.stderr); continue
        for g, tiers in p.items():
            if len(tiers) < 2: continue
            k = (country, g)
            if k not in best or len(tiers) > len(best[k][0]): best[k] = (tiers, art, confed)
    out = ['BEGIN;', 'CREATE TEMP TABLE wd (pyramid text, gender text, tier smallint, name text, wiki text, teams smallint, '
           'src text, ord int) ON COMMIT DROP;']
    for (country, g), (tiers, art, confed) in sorted(best.items()):
        cs = slug(country)
        src = 'https://en.wikipedia.org/wiki/' + urllib.parse.quote(art.replace(' ', '_'))
        if confed:   # a country the competitions list doesn't have
            out.append(f"INSERT INTO world_countries (slug, name, confed) VALUES ({q(cs)}, {q(country)}, {q(confed)}) ON CONFLICT (slug) DO NOTHING;")
            out.append(f"INSERT INTO world_pyramids (country_id, slug, name, source_url, fetched_at) SELECT id, {q(cs)}, {q(country)}, "
                       f"{q(src)}, now() FROM world_countries WHERE slug = {q(cs)} ON CONFLICT (slug) DO NOTHING;")
        i = 0
        for lv in sorted(tiers):
            for name, wiki, teams in tiers[lv]:
                out.append(f"INSERT INTO wd VALUES ({q(cs)}, {q(g)}, {lv}, {q(name)}, {q(wiki)}, {q(teams)}, {q(src)}, {i});")
                i += 1
    out.append("""
-- deeper = the article has more levels than the competitions list's own rows
CREATE TEMP TABLE wd_deeper ON COMMIT DROP AS
SELECT p.id AS pyramid_id, wd.pyramid, wd.gender FROM wd JOIN world_pyramids p ON p.slug = wd.pyramid
 GROUP BY p.id, wd.pyramid, wd.gender
HAVING count(DISTINCT wd.tier) > (SELECT count(DISTINCT l.tier) FROM world_pyramid_leagues l
                                    WHERE l.pyramid_id = p.id AND l.gender = wd.gender AND l.source_url IS NULL);
-- the list's own fuller name for the same league ("Super League" → "Swiss Super League"), same level
UPDATE wd SET name = l.name, wiki = coalesce(wd.wiki, l.wiki_title)
  FROM wd_deeper d JOIN world_pyramid_leagues l ON l.pyramid_id = d.pyramid_id AND l.source_url IS NULL
 WHERE wd.pyramid = d.pyramid AND wd.gender = d.gender AND l.gender = wd.gender AND l.tier = wd.tier
   AND lower(l.name) LIKE '% ' || lower(wd.name)
   AND NOT EXISTS (SELECT 1 FROM wd w2 WHERE w2.pyramid = wd.pyramid AND w2.gender = wd.gender AND w2.tier = wd.tier AND w2.name = l.name);
DELETE FROM world_pyramid_leagues l USING wd_deeper d
 WHERE l.pyramid_id = d.pyramid_id AND l.gender = d.gender
   AND (l.source_url IS NOT NULL OR l.tier IN (SELECT tier FROM wd WHERE wd.pyramid = d.pyramid AND wd.gender = d.gender));
INSERT INTO world_pyramid_leagues (pyramid_id, gender, tier, name, wiki_title, team_count, source_url, sort_order)
SELECT d.pyramid_id, wd.gender, wd.tier, wd.name, wd.wiki, wd.teams, wd.src, 10000 + wd.ord
  FROM wd JOIN wd_deeper d ON d.pyramid = wd.pyramid AND d.gender = wd.gender
ON CONFLICT (pyramid_id, gender, tier, name) DO NOTHING;
UPDATE world_pyramids p SET fetched_at = now() FROM wd_deeper d WHERE p.id = d.pyramid_id;
SELECT count(*) AS deepened FROM wd_deeper;
COMMIT;""")
    print('\n'.join(out))

if __name__ == '__main__':
    main()
