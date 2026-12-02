#!/usr/bin/env python3
"""Every club in a country's pyramid, where Wikipedia keeps one list of them (mig 5270; owner 12/02 "lets list all
england clubs and then we can after seeing decide").

England: "List of football clubs in England" — A–Z tables of Club | League/Division | Lvl | Nickname (the national
system, levels 1–10, ~1,100 clubs). One table lists clubs moving between seasons with both seasons' columns; the
latest season's columns are read. Each club is tied to its league row (world_pyramid_leagues) by name where one
matches; league_text keeps the source's wording either way.
Prints SQL (replaces the country's clubs). Usage: clubs.py [--cache DIR] | psql …   (run.sh runs it after deepen.py)
"""
import os, re, sys, urllib.parse
from bs4 import BeautifulSoup
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from load import q
from deepen import fetch_html, grid

LISTS = {'england': 'List of football clubs in England'}

def clubs(html):
    soup = BeautifulSoup(html, 'html.parser')
    out, seen = [], set()
    for tb in soup.find_all('table'):
        if 'wikitable' not in (tb.get('class') or []): continue
        g = grid(tb)
        if not g: continue
        h = [c['t'] for c in g[0]]
        if not h or h[0] != 'Club' or 'Lvl' not in h: continue
        lg = max(i for i, x in enumerate(h) if 'League' in x)      # the latest season's league column …
        lv = next(i for i in range(lg + 1, len(h)) if h[i] == 'Lvl')   # … and its level
        nick = h.index('Nickname') if 'Nickname' in h else None
        for r in g[1:]:
            if len(r) <= lv: continue
            name = re.sub(r'\s*\(.*?\)$', '', r[0]['t']).strip()
            level = re.match(r'\d+', r[lv]['t'])
            if not name or not level or name in seen: continue
            seen.add(name)
            wiki = next((l for l in r[0]['links'] if 'redlink' not in l), None)
            league = re.sub(r'^(relegated to|promoted to|resigned\W+joined|joined|transferred to)\s+', '', r[lg]['t'], flags=re.I)
            out.append((name, wiki, league, int(level.group()), r[nick]['t'] if nick is not None else None))
    return out

def main():
    args = sys.argv[1:]
    cache = args[args.index('--cache') + 1] if '--cache' in args else None
    out = ['BEGIN;']
    for slug, art in LISTS.items():
        src = 'https://en.wikipedia.org/wiki/' + urllib.parse.quote(art.replace(' ', '_'))
        rows = clubs(fetch_html(art, cache))
        if len(rows) < 50:
            print(f'-- {art}: only {len(rows)} clubs read, left alone', file=sys.stderr); continue
        pid = f"(SELECT id FROM world_pyramids WHERE slug = {q(slug)})"
        out.append(f"DELETE FROM world_pyramid_clubs WHERE pyramid_id = {pid};")
        for i, (name, wiki, league, level, nick) in enumerate(rows):
            out.append(f"INSERT INTO world_pyramid_clubs (pyramid_id, gender, name, wiki_title, nickname, league_text, level, source_url, sort_order) "
                       f"VALUES ({pid}, 'men', {q(name)}, {q(wiki)}, {q(nick or None)}, {q(league)}, {level}, {q(src)}, {i});")
        # tie each club to its league row: same level, and the league's name = the source's wording (case, '&'/'and'
        # and spacing aside), else the longest league name the wording starts with
        out.append(f"""
UPDATE world_pyramid_clubs c SET league_id = (
  SELECT l.id FROM world_pyramid_leagues l
   WHERE l.pyramid_id = c.pyramid_id AND l.gender = c.gender AND l.tier = c.level
     AND (fh_norm_league(l.name) = fh_norm_league(c.league_text) OR fh_norm_league(c.league_text) LIKE fh_norm_league(l.name) || '%'
          OR fh_norm_league(l.name) LIKE fh_norm_league(c.league_text) || '%')
   ORDER BY fh_norm_league(l.name) = fh_norm_league(c.league_text) DESC, length(l.name) DESC LIMIT 1)
 WHERE c.pyramid_id = {pid};
-- the rest: the same-level league sharing the most distinctive words (at least two)
UPDATE world_pyramid_clubs c SET league_id = (
  SELECT l.id FROM world_pyramid_leagues l
   WHERE l.pyramid_id = c.pyramid_id AND l.gender = c.gender AND l.tier = c.level
     AND cardinality(ARRAY(SELECT unnest(fh_league_words(l.name)) INTERSECT SELECT unnest(fh_league_words(c.league_text)))) >= 2
   ORDER BY cardinality(ARRAY(SELECT unnest(fh_league_words(l.name)) INTERSECT SELECT unnest(fh_league_words(c.league_text)))) DESC,
            cardinality(fh_league_words(l.name)) LIMIT 1)
 WHERE c.pyramid_id = {pid} AND c.league_id IS NULL;""")
    out.append('COMMIT;')
    print('\n'.join(out))

if __name__ == '__main__':
    main()
