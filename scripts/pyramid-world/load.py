#!/usr/bin/env python3
"""Load every country's domestic league pyramid into world_countries / world_pyramids / world_pyramid_leagues.

Source: Wikipedia "List of association football competitions" (parse_lafc.py). Rerunnable: each country's domestic
pyramid is replaced whole. The United States is skipped here — its pyramid is the site's own (pro_leagues +
pyramid_competitions); its NCAA pyramid comes from ncaa.py.
Usage: load.py [--wikitext FILE] | psql …   (prints SQL; scripts/pyramid-world/run.sh pipes it into the DB)
"""
import json, os, re, subprocess, sys, unicodedata, urllib.parse, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import parse_lafc

PAGE = 'List_of_association_football_competitions'
UA = 'footballhome-pyramid/1.0 (generic client)'
SKIP = {'United States'}

def fetch(page):
    url = 'https://en.wikipedia.org/w/api.php?' + urllib.parse.urlencode(
        {'action': 'parse', 'page': page, 'prop': 'wikitext', 'format': 'json', 'formatversion': 2})
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': UA}), timeout=60) as r:
        return json.load(r)['parse']['wikitext']

def slug(name):
    s = unicodedata.normalize('NFKD', name).encode('ascii', 'ignore').decode().lower()
    return re.sub(r'[^a-z0-9]+', '-', s).strip('-')

def q(v):
    return 'NULL' if v is None else "'" + str(v).replace("'", "''") + "'"

def confed_of(heading):
    m = re.match(r'([A-Z]+)', heading or '')
    return m.group(1) if m else None

def main():
    args = sys.argv[1:]
    text = open(args[args.index('--wikitext') + 1], encoding='utf-8').read() if '--wikitext' in args else fetch(PAGE)
    rows = parse_lafc.parse(text)
    by = {}
    for r in rows:
        if r['country'] in SKIP: continue
        by.setdefault((r['country'], confed_of(r['confed'])), []).append(r)
    src = 'https://en.wikipedia.org/wiki/' + PAGE
    out = ['BEGIN;']
    for (country, confed), rs in sorted(by.items()):
        cs = slug(country)
        out.append(f"INSERT INTO world_countries (slug, name, confed) VALUES ({q(cs)}, {q(country)}, {q(confed)}) "
                   f"ON CONFLICT (slug) DO UPDATE SET name = EXCLUDED.name, confed = EXCLUDED.confed;")
        out.append(f"INSERT INTO world_pyramids (country_id, slug, name, source_url, fetched_at) "
                   f"SELECT id, {q(cs)}, {q(country)}, {q(src)}, now() FROM world_countries WHERE slug = {q(cs)} "
                   f"ON CONFLICT (slug) DO UPDATE SET source_url = EXCLUDED.source_url, fetched_at = now();")
        out.append(f"DELETE FROM world_pyramid_leagues WHERE pyramid_id = (SELECT id FROM world_pyramids WHERE slug = {q(cs)});")
        seen = set()
        for i, r in enumerate(rs):
            key = (r['gender'], r['tier'], r['name'])
            if key in seen: continue
            seen.add(key)
            out.append(f"INSERT INTO world_pyramid_leagues (pyramid_id, gender, tier, name, wiki_title, group_name, sort_order) "
                       f"SELECT id, {q(r['gender'])}, {r['tier']}, {q(r['name'])}, {q(r['wiki'])}, {q(r['group'])}, {i} "
                       f"FROM world_pyramids WHERE slug = {q(cs)};")
    # the USA: in the picker; its own pyramid is the site's
    out.append("INSERT INTO world_countries (slug, name, confed) VALUES ('united-states', 'United States', 'CONCACAF') "
               "ON CONFLICT (slug) DO NOTHING;")
    out.append('COMMIT;')
    print('\n'.join(out))
    print(f'-- {len(by)} countries, {sum(len(v) for v in by.values())} league rows', file=sys.stderr)

if __name__ == '__main__':
    main()
