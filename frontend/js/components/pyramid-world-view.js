// pyramid-world-view.js — 🌍 every country's pyramid on #pyramid (mig 5216).
// Owner 12/01: "pick country then it would show thier pyradmid" · "this will grow beyond pills so it needs to be drop
// downs" · "whatever you think would work best" · "we want to try to get all countries domestic league pyramdids and
// in us ncaa too" · "ncaa in us would start at 4th divions for d1".
//
// PyramidCountryPicker — the 🌍 button on the page's title line: a type-to-search list of every country, grouped by
//   confederation (200+ is too many for pills or one long drop-down). The United States lists its pyramids: the USA
//   soccer pyramid (the page's own views) and NCAA.
// PyramidWorldView — one pyramid from GET /api/pyramid/world?p=<slug>: a stack of levels, narrow at the top and wide
//   at the bottom, each level's leagues as chips; Men / Women pills when both are known. Levels are numbered in the
//   country's whole pyramid (NCAA Division I = level 4).
// Wording: message_templates kind apsl_pyramid, tiers world_*.

class PyramidCountryPicker {
  constructor(screen) {
    this.screen = screen;
    this.countries = null;   // [{slug, name, confed, pyramids:[{slug, name, top_level, affiliated}]}]
    this.open = false;
    this._loading = null;
  }

  static css() {
    return `
      .wp-pick { position:relative; }
      .wp-pick > .ap-pill { font-weight:700; }
      .wp-list { position:absolute; left:0; top:calc(100% + 4px); z-index:1450; width:min(340px, 92vw); max-height:min(70vh, 620px);
                 overflow:auto; box-sizing:border-box; padding:8px; background:var(--card-bg, #111827);
                 border:1px solid var(--border-color, #374151); border-radius:12px; box-shadow:0 8px 28px rgba(0,0,0,0.55); }
      .wp-list[hidden] { display:none; }
      .wp-list input { width:100%; box-sizing:border-box; padding:7px 12px; border-radius:999px; font-size:0.9rem; min-height:0; margin-bottom:6px; }
      .wp-list h5 { margin:8px 6px 3px; font-size:0.66rem; text-transform:uppercase; letter-spacing:0.08em; opacity:0.6; }
      .wp-list button { display:block; width:100%; text-align:left; min-height:0; padding:6px 8px; border:0; border-radius:8px;
                        background:transparent; color:inherit; font-size:0.88rem; cursor:pointer; }
      .wp-list button:hover, .wp-list button.on { background:rgba(148,163,184,0.18); }
      .wp-list button.on { font-weight:800; }
      .wp-list button small { opacity:0.6; margin-left:6px; }
      .wp-list button[hidden], .wp-list h5[hidden] { display:none; }`;
  }

  load() {
    if (this.countries || this._loading) return this._loading || Promise.resolve();
    this._loading = this.screen.auth.fetch('/api/pyramid/world')
      .then((r) => r.json()).then((b) => { this.countries = b.countries || []; })
      .catch(() => { this.countries = []; })
      .finally(() => { this._loading = null; });
    return this._loading;
  }

  // the pyramid a slug names: {country, pyramid} (pyramid null = the USA's own views)
  find(slug) {
    for (const c of this.countries || []) {
      if (c.slug === slug) return { country: c, pyramid: c.slug === 'united-states' ? null : (c.pyramids[0] || null) };
      const p = c.pyramids.find((x) => x.slug === slug || (x.slug === `usa-${slug}`));
      if (p) return { country: c, pyramid: p };
    }
    return null;
  }

  // the button's label: the country (or the USA's own pyramid) in view
  label(current) {
    const s = this.screen;
    return s._copy('world_pick', { country: current || s._copy('world_usa') });
  }

  html(current, on) {
    const esc = (t) => this.screen.escapeHtml(t == null ? '' : String(t));
    return `<div class="wp-pick"><button class="ap-pill" data-wp="toggle">${esc(this.label(current))}</button>
      <div class="wp-list"${this.open ? '' : ' hidden'}>${this.open ? this._listHtml(on) : ''}</div></div>`;
  }

  _listHtml(on) {
    const s = this.screen, esc = (t) => s.escapeHtml(t == null ? '' : String(t));
    if (!this.countries) return `<div class="fc-none">…</div>`;
    const groups = new Map();
    for (const c of this.countries) {
      const k = c.confed || '—';
      if (!groups.has(k)) groups.set(k, []);
      groups.get(k).push(c);
    }
    const item = (slug, text, sub, name) => `<button data-wp-go="${esc(slug)}" data-name="${esc(name.toLowerCase())}"${slug === on ? ' class="on"' : ''}>${esc(text)}${sub ? `<small>${esc(sub)}</small>` : ''}</button>`;
    let out = `<input type="search" autocomplete="off" data-wp="search" placeholder="${esc(s._copy('world_search'))}">`;
    for (const [confed, cs] of [...groups.entries()].sort((a, b) => a[0].localeCompare(b[0]))) {
      out += `<h5>${esc(confed)}</h5>`;
      for (const c of cs) {
        if (c.slug === 'united-states') {
          out += item('united-states', c.name, s._copy('world_usa'), c.name);
          for (const p of c.pyramids) out += item(p.slug.replace(/^usa-/, ''), c.name, p.name, `${c.name} ${p.name}`);
        } else if (c.pyramids.length) out += item(c.slug, c.name, '', c.name);
      }
    }
    return out;
  }

  toggle(open) {
    this.open = open == null ? !this.open : !!open;
    if (this.open && !this.countries) this.load().then(() => this.screen._renderBar());
    this.screen._renderBar();
    if (this.open) { const i = this.screen.find('.wp-list input'); if (i) i.focus(); }
  }

  filter(q) {
    const t = q.trim().toLowerCase();
    this.screen.findAll('.wp-list button').forEach((b) => { b.hidden = !!t && !b.dataset.name.includes(t); });
    this.screen.findAll('.wp-list h5').forEach((h) => {
      let n = h.nextElementSibling, any = false;
      while (n && n.tagName !== 'H5') { if (!n.hidden) any = true; n = n.nextElementSibling; }
      h.hidden = !any;
    });
  }
}

class PyramidWorldView {
  constructor(screen) {
    this.screen = screen;
    this.slug = null; this.data = null; this.err = ''; this.gender = 'men';
  }

  static css() {
    return `
      .wv { display:flex; flex-direction:column; align-items:center; gap:6px; padding:6px 0 16px; }
      .wv-lv { display:flex; align-items:stretch; gap:10px; width:100%; }
      .wv-n { flex:0 0 62px; font-size:0.72rem; font-weight:700; opacity:0.6; text-align:right; padding-top:9px; white-space:nowrap; }
      .wv-row { flex:1 1 auto; display:flex; justify-content:center; }
      .wv-band { display:flex; flex-wrap:wrap; justify-content:center; gap:5px; padding:6px; box-sizing:border-box;
                 border-radius:10px; background:rgba(37,99,235,0.10); border:1px solid rgba(96,165,250,0.30); }
      .wv-lg { padding:5px 11px; border-radius:8px; background:var(--card-bg, #111827); border:1px solid rgba(148,163,184,0.35);
               font-size:0.84rem; font-weight:700; line-height:1.25; text-align:center; }
      .wv-lg small { display:block; font-weight:500; font-size:0.7rem; opacity:0.65; }
      .wv-lv.top .wv-lg { font-size:0.95rem; border-color:#fbbf24; }
      .wv-src { font-size:0.75rem; opacity:0.6; margin-top:10px; text-align:center; }
      .wv-src a { color:inherit; }
      .wv-tag { font-size:0.75rem; font-weight:700; color:#fbbf24; }`;
  }

  async load(slug) {
    if (this.slug === slug && (this.data || this.err)) return;
    this.slug = slug; this.data = null; this.err = '';
    try {
      const r = await this.screen.auth.fetch(`/api/pyramid/world?p=${encodeURIComponent(slug)}`);
      const b = await r.json().catch(() => ({}));
      if (!r.ok) throw new Error(b.error || `HTTP ${r.status}`);
      this.data = b.pyramid;
      if (!this._leagues('men').length && this._leagues('women').length) this.gender = 'women';
    } catch (e) { this.err = e.message || 'Failed to load.'; }
  }

  _leagues(g) { return this.data ? this.data.leagues.filter((l) => l.gender === g) : []; }

  // the page title for this pyramid (the bar's .t)
  title() {
    const s = this.screen, d = this.data;
    if (!d) return '';
    return d.country_slug === 'united-states' ? d.name : s._copy('world_title', { country: d.country });
  }

  totals() {
    const ls = this._leagues(this.gender);
    return this.screen._copy('world_totals', { leagues: ls.length, tiers: new Set(ls.map((l) => l.level)).size });
  }

  // Men / Women pills (only when the source has both)
  pills() {
    const s = this.screen, esc = (t) => s.escapeHtml(t);
    if (!this._leagues('men').length || !this._leagues('women').length) return '';
    return ['men', 'women'].map((g) => `<button class="ap-pill ${this.gender === g ? 'on' : ''}" data-wv-g="${g}">${esc(s._copy(`world_${g}`))}</button>`).join('');
  }

  html() {
    const s = this.screen, esc = (t) => s.escapeHtml(t == null ? '' : String(t));
    if (this.err) return `<div class="error">${esc(this.err)}</div>`;
    if (!this.data) return `<div class="loading">${esc(s._copy('world_loading', { country: this.slug }))}</div>`;
    const ls = this._leagues(this.gender);
    if (!ls.length) return `<div class="fc-none">${esc(s._copy('world_empty', { country: this.data.country }))}</div>`;
    const levels = [...new Set(ls.map((l) => l.level))].sort((a, b) => a - b);
    const top = levels[0], n = levels.length;
    const rows = levels.map((lv, i) => {
      const here = ls.filter((l) => l.level === lv);
      // narrow at the top, wide at the bottom: a real pyramid's outline
      const w = n === 1 ? 60 : Math.round(34 + (66 * i) / (n - 1));
      const chips = here.map((l) => {
        const sub = [l.group && !l.name.includes(l.group) ? l.group : '', l.teams ? s._copy('world_teams', { n: l.teams }) : ''].filter(Boolean).join(' · ');
        const href = l.wiki ? ` title="${esc(l.wiki)}"` : '';
        return `<div class="wv-lg"${href}>${esc(l.name)}${sub ? `<small>${esc(sub)}</small>` : ''}</div>`;
      }).join('');
      return `<div class="wv-lv${lv === top ? ' top' : ''}"><div class="wv-n">${esc(s._copy('world_level', { n: lv }))}</div>
        <div class="wv-row"><div class="wv-band" style="width:${w}%">${chips}</div></div></div>`;
    }).join('');
    const d = this.data;
    const date = d.fetched_at ? new Date(d.fetched_at).toLocaleDateString() : '';
    const src = d.source_url ? `<a href="${esc(d.source_url)}" target="_blank" rel="noopener">${esc(s._copy('world_source', { date }))}</a>` : '';
    // levels read from the country's own "<X> football league system" article (mig 5260): link each one
    const arts = [...new Set(ls.map((l) => l.src).filter(Boolean))];
    const also = arts.length ? `<div>${esc(s._copy('world_source_also', { articles: '\u0000' })).split('\u0000').join(arts.map((u) =>
      `<a href="${esc(u)}" target="_blank" rel="noopener">${esc(decodeURIComponent(u.split('/wiki/')[1] || u).replace(/_/g, ' '))}</a>`).join(', '))}</div>` : '';
    return `<div class="wv">${d.affiliated ? '' : `<div class="wv-tag">${esc(s._copy('world_unaffiliated'))}</div>`}${rows}
      <div class="wv-src">${src}${also}</div></div>`;
  }
}

window.PyramidCountryPicker = PyramidCountryPicker;
window.PyramidWorldView = PyramidWorldView;
