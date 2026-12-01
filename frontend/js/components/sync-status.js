// SyncStatus — one thin line at the top showing every outside sync behind
// the page you're on (owner 12/01: "pages should load w/o groupme … then
// assemble in later" · "show in red if sync fails … last sync in green if
// it synced on that page load" · "failed sync in red with last date
// synced. syncing in yellow with last successful sync, synced in green
// with timestamp too" · "this could go at top and show all the things
// synced").
//
// Sits in #top-banners right under the boot line.  ONE line for all of it:
//   🟢 Synced 12:05                                  (every source fine)
//   🟡 Syncing… · last synced 12:04                  (something still pulling)
//   🔴 CASA fixtures sync failed · last synced 12:04 (each failed one by name)
// Tap → every source on its own chip.
// Starts again each time a screen opens (navigation.goTo → begin()).
//
// Sources report with SyncStatus.report(key, {state:'syncing'|'ok'|'failed', at}),
// or from the backend: any answer whose pulls run in the background
// (core/BackgroundSync.h — fixtures, film, opponent crests) carries X-Sync.
// LeagueApps reports itself: every laGet answer carries X-LA-Synced-At /
// X-LA-Refreshing / X-LA-Failed (backend core/Controller.cpp LaCache);
// while a refresh runs the page waits on GET /api/la-sync/wait (≤ 30 s,
// then red) and, when the refresh changed what the page shows, draws the
// screen again (skipped while you're typing).
//
// Words: message_templates kind 'sync_status' (source names = tier
// 'source_<key>'; syncing / ok / failed / never).
(function () {
  const esc = (s) => String(s == null ? '' : s)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  const copy = (tier, tokens, fb) =>
    (window.MessageCopy && MessageCopy.has && MessageCopy.has('sync_status', tier) && MessageCopy.block('sync_status', tier, tokens || {})) || fb;

  const COLORS = { syncing: '#fbbf24', ok: '#4ade80', failed: '#f87171' };
  const LINE = 18;

  let page = 0;              // bumps every screen open
  let sources = {};          // key → { state, at: Date|null }
  let open = false;          // phone: the full list
  let el = null;

  function when(d) {
    if (!d) return copy('never', {}, 'never');
    const now = new Date();
    const t = d.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
    if (d.toDateString() === now.toDateString()) return t;
    return d.toLocaleDateString([], { month: 'short', day: 'numeric' }) + ' ' + t;
  }
  function chipText(key, s) {
    const source = copy('source_' + key, {}, s.label || key.replace(/_/g, ' '));
    const at = when(s.at);
    if (s.unseen) return copy('unseen', { source }, `${source} waiting for first check`);
    if (s.stale) return copy('stale', { source, at: when(s.checkedAt) }, `${source} not checked since ${when(s.checkedAt)}`);
    if (s.state === 'syncing') return copy('syncing', { source, at }, `${source} syncing… · last synced ${at}`);
    if (s.state === 'failed' && s.slow) return copy('slow', { source, at }, `${source} still syncing after 30 s · last synced ${at}`);
    if (s.state === 'failed')  return copy('failed',  { source, at }, `${source} sync failed · last synced ${at}`);
    return copy('ok', { source, at }, `${source} synced ${at}`);
  }

  function ensureEl() {
    if (el && document.body.contains(el)) return el;
    el = document.createElement('div');
    el.id = 'sync-status';
    el.setAttribute('role', 'status');
    el.setAttribute('aria-live', 'polite');
    el.style.cssText = 'display:none; background:#030712; color:#cbd5e1; cursor:pointer;'
      + ' font:11px/' + LINE + 'px ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;';
    el.addEventListener('click', () => { open = !open; paint(); });
    const stack = document.getElementById('top-banners');
    const boot = document.getElementById('boot-log');
    if (stack) stack.insertBefore(el, boot && boot.parentNode === stack ? boot.nextSibling : stack.firstChild);
    else document.body.insertBefore(el, document.body.firstChild);
    return el;
  }

  // ONE line (owner 12/01: "why only LeagueApps? should it just be Sync in
  // general and if there is a problem then list the specific one the
  // failed?"): every source fine → "● Synced 8:25" (the oldest last-sync on
  // the page); still pulling → "● Syncing… · last synced 8:20"; any failure
  // → each failed source by name in red.  Tap → every source, one per chip.
  function paint() {
    const keys = Object.keys(sources);
    const box = ensureEl();
    if (!keys.length) { box.style.display = 'none'; return; }
    const span = (state, text) => `<span style="white-space:nowrap; color:${COLORS[state]};">● ${esc(text)}</span>`;
    const failed = keys.filter(k => sources[k].state === 'failed');
    const syncing = keys.filter(k => sources[k].state === 'syncing');
    const oldest = (ks) => ks.map(k => sources[k].at).filter(Boolean).sort((a, b) => a - b)[0] || null;
    let summary;
    if (failed.length) {
      const fine = keys.length - failed.length;
      summary = failed.map(k => span('failed', chipText(k, sources[k]))).join('')
        + (fine ? `<span style="opacity:0.5;">${esc(copy('others_ok', { n: fine }, `+${fine} synced`))}</span>` : '');
    } else if (syncing.length) {
      summary = span('syncing', copy('all_syncing', { at: when(oldest(syncing)) }, `Syncing… · last synced ${when(oldest(syncing))}`));
    } else {
      summary = span('ok', copy('all_ok', { at: when(oldest(keys)) }, `Synced ${when(oldest(keys))}`));
    }
    const detail = open && keys.length
      ? `<div style="display:flex; flex-wrap:wrap; gap:0 14px; padding:0 10px; border-top:1px solid #1f2937;">${keys.map(k => span(sources[k].state, chipText(k, sources[k]))).join('')}</div>`
      : '';
    box.innerHTML = `<div style="display:flex; flex-wrap:wrap; gap:0 14px; padding:0 10px;">${summary}</div>${detail}`;
    box.style.display = '';
  }

  function begin(screen) {
    page++; sources = {}; open = false; paint(); health(screen, page);
    // Names/wording are DB rows: repaint once they're in (first load).
    const auth = window.app && window.app.auth;
    if (window.MessageCopy && auth && !(MessageCopy.has && MessageCopy.has('sync_status', 'ok'))) MessageCopy.load(auth).then(paint).catch(() => {});
  }

  // ── Scheduled jobs (sync_health, mig 4165) ───────────────────────────
  // What pulls on its own clock (LA members / payments every 5 min, the
  // Google Calendar timer, CASA Instagram scores …) and feeds this screen:
  // 🟢 last check worked · 🔴 last check failed, or no check within its
  // limit (the job stopped) · 🟡 not reported yet since the server started.
  async function health(screen, myPage) {
    if (!screen) return;
    const auth = window.app && window.app.auth;
    if (!auth || !auth.token) return;
    let rows = null;
    try {
      const res = await auth.fetch('/api/sync/health?screen=' + encodeURIComponent(screen));
      rows = res.ok ? await res.json() : null;
    } catch (_) { rows = null; }
    if (myPage !== page || !Array.isArray(rows)) return;
    for (const r of rows) {
      if (sources[r.key] && sources[r.key].state !== 'ok') continue;   // a live pull on this page says more
      const at = parseAt(r.at);
      if (r.state === 'ok') report(r.key, { state: 'ok', at, label: r.label });
      else if (r.state === 'unseen') report(r.key, { state: 'syncing', unseen: true, label: r.label });
      else report(r.key, { state: 'failed', at, label: r.label, stale: r.state === 'stale', checkedAt: parseAt(r.checked_at) });
    }
  }

  function report(key, s) {
    const prev = sources[key] || {};
    sources[key] = { state: s.state, at: s.at || null, slow: !!s.slow, label: s.label || prev.label,
                     stale: !!s.stale, unseen: !!s.unseen, checkedAt: s.checkedAt || null };
    paint();
  }

  // ── LeagueApps (laGet headers) ───────────────────────────────────────
  const la = { page: -1, at: null, failed: false, slow: false, waiting: {} };
  const parseAt = (v) => { const d = v ? new Date(v) : null; return d && !isNaN(d) ? d : null; };

  function laPaint() {
    const running = Object.keys(la.waiting).length > 0;
    report('leagueapps', { state: la.failed || la.slow ? 'failed' : running ? 'syncing' : 'ok', at: la.at, slow: la.slow && !la.failed });
  }

  function laNote(res) {
    if (!res || !res.headers) return;
    const refreshing = res.headers.get('X-LA-Refreshing');
    const syncedAt = res.headers.get('X-LA-Synced-At');
    const failed = res.headers.get('X-LA-Failed') === '1';
    if (!refreshing && !syncedAt && !failed) return;   // not an LA-backed answer
    if (la.page !== page) { la.page = page; la.at = null; la.failed = false; la.slow = false; la.waiting = {}; }
    const at = parseAt(syncedAt);
    if (at && (!la.at || at < la.at)) la.at = at;      // the oldest data on the page
    if (failed) la.failed = true;
    if (refreshing && !la.waiting[refreshing]) {
      la.waiting[refreshing] = true;
      laWait(refreshing, page);
    }
    laPaint();
  }

  // ≤ 30 s → red "still syncing"; keeps waiting (3 more rounds) and turns
  // green if it lands after all.
  async function laWait(token, myPage, round = 0) {
    let body = null;
    try {
      const auth = window.app && window.app.auth;
      const res = auth ? await auth.fetch('/api/la-sync/wait?t=' + encodeURIComponent(token))
                       : await fetch('/api/la-sync/wait?t=' + encodeURIComponent(token), { cache: 'no-store' });
      body = await res.json();
    } catch (_) { body = null; }
    if (myPage !== page || la.page !== myPage) return;   // you've moved on
    if (body && !body.done && round < 3) { la.slow = true; laPaint(); return laWait(token, myPage, round + 1); }
    delete la.waiting[token];
    la.slow = false;
    if (!body || !body.done || !body.ok) la.failed = true;
    const at = body && parseAt(body.synced_at);
    if (body && body.ok && at) la.at = at;
    laPaint();
    if (body && body.ok && body.changed) redraw();
  }

  // ── Every other source (X-Sync header, backend core/BackgroundSync.h) ─
  // "key|state|syncedAt|gen:changes;…" — one entry per background pull the
  // answer kicked; a running one is waited on like LeagueApps.
  const gen = { page: -1, waiting: {} };
  function genNote(res) {
    const h = res && res.headers && res.headers.get('X-Sync');
    if (!h) return;
    if (gen.page !== page) { gen.page = page; gen.waiting = {}; }
    for (const part of h.split(';')) {
      const [key, state, at, gc] = part.split('|');
      if (!key) continue;
      const prev = sources[key];
      // A second answer for the same source on this page never turns red back to green.
      const st = prev && prev.state === 'failed' && state !== 'failed' && !gen.waiting[key] ? 'failed' : state;
      report(key, { state: st, at: parseAt(at) || (prev && prev.at) });
      if (state === 'syncing' && !gen.waiting[key]) { gen.waiting[key] = true; genWait(key, `${key}|${gc}`, page); }
    }
  }
  async function genWait(key, token, myPage, round = 0) {
    let body = null;
    try {
      const auth = window.app && window.app.auth;
      const url = '/api/sync/wait?t=' + encodeURIComponent(token);
      const res = auth ? await auth.fetch(url) : await fetch(url, { cache: 'no-store' });
      body = await res.json();
    } catch (_) { body = null; }
    if (myPage !== page) return;
    if (body && !body.done && round < 3) {
      report(key, { state: 'failed', slow: true, at: (sources[key] || {}).at });
      return genWait(key, token, myPage, round + 1);
    }
    delete gen.waiting[key];
    const prev = sources[key] || {};
    const at = (body && parseAt(body.synced_at)) || prev.at || null;
    report(key, { state: body && body.done && body.ok ? 'ok' : 'failed', at });
    if (body && body.ok && body.changed) redraw();
  }

  // ── Sources pulled inline by a request (no header): watched by path ──
  // GroupMe feeds, weather, the league-forms sheet (standing line), carpool
  // routing — the request IS the pull, so 🟡 while it runs, then 🟢 / 🔴.
  // Polls (the chat ticks) only update a source already on the line — no
  // yellow flash every few seconds.  Last good time per source is kept in
  // localStorage so a red one can say when it last worked.
  const WATCH = [
    { key: 'groupme', re: /^\/api\/(opponents\/groupme|my\/groupme\/feed)(\?|$)/,
      ok: async (res) => {
        if (!res.ok) return false;
        const b = await res.clone().json().catch(() => null);
        return !(b && Array.isArray(b.feeds) && b.feeds.some(f => f && f.error));
      } },
    { key: 'weather', re: /^\/api\/weather(\?|$)/ },
    { key: 'sheets_standing', re: /^\/api\/payments\/standing(\?|$)/ },
    { key: 'carpool_routing', re: /^\/api\/carpool\/(\d+|requests\/\d+\/options)(\?|$)/ },
  ];
  const SLOW_MS = 30000;
  const lastGood = (key) => { try { return parseAt(localStorage.getItem('fhSyncAt:' + key)); } catch (_) { return null; } };
  const keepGood = (key, d) => { try { localStorage.setItem('fhSyncAt:' + key, d.toISOString()); } catch (_) {} };
  const inflight = {};   // key → count on this page

  function watchStart(w, myPage) {
    const shown = sources[w.key];
    inflight[w.key] = (inflight[w.key] || 0) + 1;
    if (!shown) report(w.key, { state: 'syncing', at: lastGood(w.key) });
    return setTimeout(() => {
      if (myPage === page && inflight[w.key] > 0 && (!sources[w.key] || sources[w.key].state === 'syncing'))
        report(w.key, { state: 'failed', slow: true, at: lastGood(w.key) });
    }, SLOW_MS);
  }
  async function watchEnd(w, myPage, timer, res) {
    clearTimeout(timer);
    let good = false;
    try { good = res ? (w.ok ? await w.ok(res) : res.ok) : false; } catch (_) { good = false; }
    if (myPage !== page) return;
    inflight[w.key] = Math.max(0, (inflight[w.key] || 1) - 1);
    if (good) { const now = new Date(); keepGood(w.key, now); report(w.key, { state: 'ok', at: now }); }
    else report(w.key, { state: 'failed', at: lastGood(w.key) });
  }

  // Google Calendar: the POST only queues a pull on the host; its answer
  // and GET /api/calendar/gcal-status carry gcal_calendars.last_synced_at.
  // Queued → 🟡 until that stamp moves (checked at 5 s steps; 30 s → red
  // "still syncing", gives up at 90 s); not queued (a pull ran in the last
  // minute) → 🟢 with the stamp.
  async function gcalNote(res, myPage) {
    let b = null;
    try { b = res && res.ok ? await res.clone().json() : null; } catch (_) { b = null; }
    if (myPage !== page) return;
    const d = (b && (b.data || b)) || null;
    if (!d) { report('gcal', { state: 'failed', at: lastGood('gcal') }); return; }
    const before = parseAt(d.synced_at);
    if (!d.queued) { if (before) keepGood('gcal', before); report('gcal', { state: 'ok', at: before || lastGood('gcal') }); return; }
    report('gcal', { state: 'syncing', at: before });
    const t0 = Date.now();
    const auth = window.app && window.app.auth;
    while (Date.now() - t0 < 90000) {
      await new Promise(r => setTimeout(r, 5000));
      if (myPage !== page) return;
      let at = null;
      try { const r = await (auth ? auth.fetch('/api/calendar/gcal-status') : fetch('/api/calendar/gcal-status')); const j = await r.json(); at = parseAt((j.data || j).synced_at); } catch (_) {}
      if (myPage !== page) return;
      if (at && (!before || at > before)) { keepGood('gcal', at); report('gcal', { state: 'ok', at }); return; }
      if (Date.now() - t0 >= SLOW_MS) report('gcal', { state: 'failed', slow: true, at: before });
    }
    report('gcal', { state: 'failed', at: before });
  }

  if (window.fetch && !window.fetch._syncStatus) {
    const prevFetch = window.fetch;
    const wrappedFetch = function (input, init) {
      const p = prevFetch.apply(this, arguments);
      try {
        const url = typeof input === 'string' ? input : (input && input.url) || '';
        const u = new URL(url, location.href);
        const method = String((init && init.method) || (input && input.method) || 'GET').toUpperCase();
        if (u.origin === location.origin && u.pathname.startsWith('/api/')) {
          const path = u.pathname + u.search;
          const myPage = page;
          if (method === 'POST' && u.pathname === '/api/calendar/gcal-refresh') {
            p.then((res) => gcalNote(res, myPage), () => { if (myPage === page) report('gcal', { state: 'failed', at: lastGood('gcal') }); });
          } else if (method === 'GET') {
            const w = WATCH.find(x => x.re.test(path));
            if (w) { const timer = watchStart(w, myPage); p.then((res) => watchEnd(w, myPage, timer, res), () => watchEnd(w, myPage, timer, null)); }
          }
        }
      } catch (_) { /* never in the way of the request */ }
      return p;
    };
    for (const k of Object.keys(prevFetch)) wrappedFetch[k] = prevFetch[k];   // keeps _fhViewAs
    wrappedFetch._syncStatus = true;
    window.fetch = wrappedFetch;
  }

  // Draw the screen again with the fresh data — not while you're typing.
  function redraw() {
    const a = document.activeElement;
    if (a && (a.tagName === 'INPUT' || a.tagName === 'TEXTAREA' || a.tagName === 'SELECT' || a.isContentEditable)) return;
    const app = window.app;
    const nav = app && app.navigation;
    if (!nav || !app.screenManager || !nav.currentState) return;
    const y = window.scrollY;
    const keep = { ...sources };
    app.screenManager.show(nav.currentState, nav.currentParams || {});
    sources = keep; paint();
    requestAnimationFrame(() => window.scrollTo(0, y));
  }

  // Every Auth.fetch answer is read for the LA headers (auth.js loads first).
  if (typeof Auth !== 'undefined' && Auth.prototype && Auth.prototype.fetch && !Auth.prototype.fetch._syncStatus) {
    const orig = Auth.prototype.fetch;
    const wrapped = function (path, options) {
      const p = orig.call(this, path, options);
      p.then((res) => { laNote(res); genNote(res); }, () => {});
      return p;
    };
    wrapped._syncStatus = true;
    wrapped._bootLog = orig._bootLog;
    Auth.prototype.fetch = wrapped;
  }

  window.SyncStatus = { begin, report };
})();
