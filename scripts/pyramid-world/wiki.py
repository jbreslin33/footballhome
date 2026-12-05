"""Wikipedia API for the world-pyramid scripts: polite (3 s between calls — slow is fine, owner 12/03, waits out 429s) and cached on disk
(FH_WIKI_CACHE, default ~/.cache/fh-pyramid-wiki), so a rerun only fetches what it hasn't seen."""
import hashlib, json, os, time, urllib.error, urllib.parse, urllib.request

UA = {'User-Agent': 'footballhome-pyramid/1.0 (generic client)'}
CACHE = os.environ.get('FH_WIKI_CACHE') or os.path.expanduser('~/.cache/fh-pyramid-wiki')

def api(cache=True, **params):
    params.update(format='json', formatversion=2)
    u = 'https://en.wikipedia.org/w/api.php?' + urllib.parse.urlencode(params)
    f = os.path.join(CACHE, hashlib.sha1(u.encode()).hexdigest() + '.json')
    if cache and os.path.exists(f):
        return json.load(open(f))
    for _ in range(10):
        try:
            b = json.load(urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=60))
            os.makedirs(CACHE, exist_ok=True)
            json.dump(b, open(f, 'w'))
            time.sleep(3)
            return b
        except urllib.error.HTTPError as e:
            if e.code != 429: raise
            time.sleep(int(e.headers.get('retry-after') or 20) + 2)
    raise RuntimeError('rate limited: ' + u)

def html(page):
    """An article's HTML, or None when there is no such page."""
    try:
        return api(action='parse', page=page, prop='text', redirects=1)['parse']['text']
    except urllib.error.HTTPError:
        return None
    except KeyError:
        return None

def existing(titles):
    """{asked title: the page it lands on} for those of titles that exist (redirects followed), ≤ 50 per call."""
    out = {}
    titles = list(dict.fromkeys(titles))
    chunks, cur = [], []
    for t in titles:   # ≤ 50 titles and a URL Wikipedia accepts (414 past ~8 KB)
        if cur and (len(cur) >= 50 or sum(len(urllib.parse.quote(x)) + 3 for x in cur + [t]) > 3500): chunks.append(cur); cur = []
        cur.append(t)
    if cur: chunks.append(cur)
    for ch in chunks:
        b = api(action='query', titles='|'.join(ch), redirects=1)['query']
        norm = {x['from']: x['to'] for x in b.get('normalized', [])}
        red = {x['from']: x['to'] for x in b.get('redirects', [])}
        pages = {p['title']: p for p in b.get('pages', [])}
        for t in ch:
            n = norm.get(t, t); n = red.get(n, n)
            p = pages.get(n)
            if p and not p.get('missing') and not p.get('invalid'): out[t] = n
    return out
