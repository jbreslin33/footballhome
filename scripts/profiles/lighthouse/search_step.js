// 📰 FH Assistant's step for ONE Newspapers.com SEARCH (mig 5413) — copy of record; the live copy is
// paper_fetch_policy.search_script (change it by migration, no app update).  Same reading as the 12/02 Chrome harvest
// (window.fhH): the "N matches" count, then "Show more results" until every hit is listed; each hit card gives the image
// id, "Paper • Page N", the date and the place.  The server fills __ID__ (search id) and __SPLIT__ (a count above
// which the search is too big: report the count only and the server cuts the dates in half).
// FH bridge: event(id, kind, text) kinds: results ({total, split?, results:[{id,paper,date,place,hits}]}) | fail | signin
(async function (ID, SPLIT) {
  if (window.__fhStep === ID) return;
  window.__fhStep = ID;
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const say = (k, v) => FH.event(ID, k, typeof v === 'string' ? v : JSON.stringify(v));
  const cards = () => document.querySelectorAll('[role="group"] a[href*="/image/"]').length;
  const collect = () => {
    const out = [], seen = new Set();
    document.querySelectorAll('[role="group"]').forEach(g => {
      const a = g.querySelector('a[href*="/image/"]'); if (!a) return;
      const id = (a.getAttribute('href').match(/image\/(\d+)/) || [])[1];
      if (!id || seen.has(id)) return; seen.add(id);
      const L = g.innerText.split('\n').map(s => s.trim()).filter(Boolean);
      const m = (L.find(s => /of \d+ match/.test(s)) || '').match(/of (\d+)/);
      out.push({ id, paper: L[0] || '', date: L[1] || '', place: L[2] || '', hits: m ? +m[1] : null });
    });
    return out;
  };
  let total = null;
  for (let t = 0; t < 40; t++) {
    await sleep(1500);
    if (/\/signin|\/login/.test(location.pathname)) { say('signin', 'Newspapers.com wants you signed in'); return; }
    const txt = document.body ? document.body.innerText : '';
    const m = txt.match(/([\d,]+)\s+match(es)?\b/i);
    if (m && (cards() > 0 || +m[1].replace(/,/g, '') === 0)) { total = +m[1].replace(/,/g, ''); break; }
    if (/\bno (results|matches)\b/i.test(txt) && t > 3) { total = 0; break; }
  }
  if (total === null) { say('fail', 'the search results never loaded'); return; }
  if (total > SPLIT) { say('results', { total, split: true, results: [] }); return; }
  let stalls = 0;
  while (cards() < total) {
    const b = [...document.querySelectorAll('button')].find(b => /Show more results/i.test(b.textContent));
    if (!b) break;
    const before = cards();
    b.click();
    await sleep(3500);
    if (cards() <= before) {
      if (++stalls > 4) break;
      await sleep(20000);           // Newspapers.com slows down a busy reader: wait, then try again
    } else stalls = 0;
  }
  say('results', { total, results: collect() });
})('__ID__', __SPLIT__);
