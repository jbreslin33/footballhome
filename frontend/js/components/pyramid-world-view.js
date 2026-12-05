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
      .wp-pick > .ap-pill { font-weight:800; background:#2563eb; color:#fff; border:1px solid #1d4ed8; }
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
          for (const p of c.pyramids) {   // the women's USL beside the men's: say so
            const nm = /women/.test(p.slug) && !/women/i.test(p.name) ? `${p.name} · ${s._copy('world_women')}` : p.name;
            out += item(p.slug.replace(/^usa-/, ''), c.name, nm, `${c.name} ${nm}`);
          }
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
    this.mode = '3d';   // 3d (mig 5275: the spinning pyramid, every league a table of its clubs) | leagues (2D levels) | clubs (the list)
    this.q = '';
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
      .wv-tag { font-size:0.75rem; font-weight:700; color:#fbbf24; }
      .wv-q { width:min(420px, 92%); box-sizing:border-box; padding:7px 14px; border-radius:999px; font-size:0.9rem; min-height:0; margin:2px 0 6px; }
      .wv-cl { display:flex; flex-wrap:wrap; justify-content:center; gap:8px; width:100%; }
      .wv-lb { flex:0 1 380px; max-width:100%; padding:7px 10px; border-radius:10px; background:var(--card-bg, #111827);
               border:1px solid rgba(148,163,184,0.35); box-sizing:border-box; }
      .wv-lb h6 { margin:0 0 4px; font-size:0.8rem; font-weight:800; }
      .wv-lb h6 small { font-weight:500; opacity:0.6; margin-left:4px; }
      .wv-lb ul { margin:0; padding:0; list-style:none; columns:2; column-gap:10px; font-size:0.78rem; line-height:1.35; }
      .wv-lb li { white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
      .wv-lb li small { opacity:0.55; margin-left:3px; }
      .wv-lb li[hidden], .wv-lb[hidden], .wv-lv[hidden] { display:none; }
      .wv-more { font-size:0.8rem; opacity:0.75; text-align:center; margin-top:8px; }
      .wv-sec { text-align:center; margin:14px 0 2px; font-size:1rem; font-weight:800; }
      .wv3 { position:relative; height:var(--ap-h, 75vh); min-height:420px; border-radius:12px; overflow:hidden; }`;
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
      if (this.mode === 'clubs' && !this._clubs(this.gender).length) this.mode = '3d';
    } catch (e) { this.err = e.message || 'Failed to load.'; }
  }

  // a league the season article plays in groups (season_clubs.py: "Regionalliga" → "Regionalliga Nord" …) keeps its
  // bare row for reruns; with no club of its own it isn't drawn beside its groups
  _leagues(g) {
    if (!this.data) return [];
    const ls = this.data.leagues.filter((l) => l.gender === g);
    const held = new Set((this.data.clubs || []).map((c) => c.league));
    return ls.filter((l) => held.has(l.id) || !ls.some((o) => o !== l && o.level === l.level && o.group && held.has(o.id)
      && o.name.toLowerCase().startsWith(l.name.toLowerCase() + ' ')));
  }
  // the sections this pyramid has (men, women; youth later) and those the All / Men / Women pills show
  sections() { return ['men', 'women'].filter((g) => this._leagues(g).length); }
  // one section at a time, never men and women together (mig 5293): the pick, else the one the pyramid has
  _shown() { const all = this.sections(), w = this.screen.who; return all.includes(w) ? [w] : all.slice(0, 1); }
  _clubs(g) { return this.data && this.data.clubs ? this.data.clubs.filter((c) => c.gender === g) : []; }

  // the page title for this pyramid (the bar's .t)
  title() {
    const s = this.screen, d = this.data;
    if (!d) return '';
    return d.country_slug === 'united-states' ? d.name : s._copy('world_title', { country: d.country });
  }

  totals() {
    const gs = this._shown(), ls = gs.flatMap((g) => this._leagues(g)), cs = gs.flatMap((g) => this._clubs(g));
    const v = { leagues: ls.length, tiers: new Set(ls.map((l) => l.level)).size, clubs: cs.length.toLocaleString() };
    return this.screen._copy(cs.length ? 'world_totals_clubs' : 'world_totals', v);
  }

  // Men / Women pills (only when the source has both)
  pills() {
    const s = this.screen, esc = (t) => s.escapeHtml(t);
    const list = ['3d', 'levels'].concat(this.sections().some((g) => this._clubs(g).length) ? ['clubs'] : []);
    const modes = list.map((m) => `<button class="ap-pill ${this.mode === (m === 'levels' ? 'leagues' : m) ? 'on' : ''}" data-wv-m="${m === 'levels' ? 'leagues' : m}">${esc(s._copy(`world_${m}_pill`))}</button>`).join('');
    return modes + s._whoPills(this.sections());
  }


  html() {
    const s = this.screen, esc = (t) => s.escapeHtml(t == null ? '' : String(t));
    if (this.err) return `<div class="error">${esc(this.err)}</div>`;
    if (!this.data) return `<div class="loading">${esc(s._copy('world_loading', { country: this.slug }))}</div>`;
    if (this.mode === '3d' && this.data.leagues.length) return `<div class="wv3"><div class="sh-stage"></div><div class="sh-rail"></div></div>`;
    // Levels / Clubs: each section shown (All = men, then women), its own heading when there are two
    const gs = this._shown();
    if (gs.length < 2) { this.gender = gs[0] || this.gender; return this._html2d(); }
    return gs.map((g) => { this.gender = g; return `<h3 class="wv-sec">${esc(s._copy(`world_${g}`))}</h3>${this._html2d()}`; }).join('');
  }

  _html2d() {
    const s = this.screen, esc = (t) => s.escapeHtml(t == null ? '' : String(t));
    const ls = this._leagues(this.gender);
    if (!ls.length && !this.data.leagues.length) return `<div class="fc-none">${esc(s._copy('world_empty', { country: this.data.country }))}</div>`;
    if (!ls.length) return `<div class="fc-none">${esc(s._copy('world_empty', { country: this.data.country }))}</div>`;
    const clubs = this._clubs(this.gender);
    const byLeague = new Map();
    for (const c of clubs) if (c.league != null) { if (!byLeague.has(c.league)) byLeague.set(c.league, []); byLeague.get(c.league).push(c); }
    this._byLeague = byLeague;
    const clubLevels = new Set(clubs.map((c) => c.level));
    let levels = [...new Set(ls.map((l) => l.level))].sort((a, b) => a - b);
    // Clubs: only the levels the club list covers; the rest summed under it
    // … from the first level the list mostly misses (under half its clubs listed; England's 11–13 hold only a few
    // clubs that dropped out of the national system)
    const listedAt = (lv) => clubs.filter((c) => c.level === lv).length;
    const sizeAt = (lv) => ls.filter((l) => l.level === lv).reduce((a, l) => a + (l.teams || 0), 0);
    const firstGap = levels.find((lv) => listedAt(lv) * 2 < sizeAt(lv) || !clubLevels.has(lv));
    const deeper = this.mode === 'clubs' && firstGap != null ? levels.filter((lv) => lv >= firstGap) : [];
    if (this.mode === 'clubs') levels = levels.filter((lv) => clubLevels.has(lv));
    const top = levels[0], n = levels.length;
    const rows = levels.map((lv, i) => {
      const here = ls.filter((l) => l.level === lv);
      // narrow at the top, wide at the bottom: a real pyramid's outline
      const w = n === 1 ? 60 : Math.round(34 + (66 * i) / (n - 1));
      if (this.mode === 'clubs') return this._clubLevel(lv, here, lv === top);
      const chips = here.map((l) => {
        const listed = byLeague.get(l.id);
        const count = listed ? s._copy('world_clubs_n', { n: listed.length }) : (l.teams ? s._copy('world_teams', { n: l.teams }) : '');
        const sub = [l.group && !l.name.includes(l.group) ? l.group : '', count].filter(Boolean).join(' · ');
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
    let more = '', csrc = '';
    if (this.mode === 'clubs') {
      const dl = ls.filter((l) => deeper.includes(l.level));
      const n = dl.reduce((a, l) => a + (l.teams || 0), 0) - clubs.filter((c) => c.level >= deeper[0]).length;
      if (dl.length) more = `<div class="wv-more">${esc(s._copy('world_clubs_more', { from: deeper[0], to: deeper[deeper.length - 1], n: n.toLocaleString(), leagues: dl.length }))}</div>`;
      const cu = [...new Set(clubs.map((c) => c.src).filter(Boolean))];
      if (cu.length) csrc = `<div>${esc(s._copy('world_clubs_source', { article: '\u0000' })).split('\u0000').join(cu.map((u) =>
        `<a href="${esc(u)}" target="_blank" rel="noopener">${esc(decodeURIComponent(u.split('/wiki/')[1] || u).replace(/_/g, ' '))}</a>`).join(', '))}</div>`;
    }
    const search = this.mode === 'clubs' ? `<input type="search" class="wv-q" data-wv-q autocomplete="off" placeholder="${esc(s._copy('world_club_search'))}" value="${esc(this.q)}">` : '';
    return `<div class="wv">${d.affiliated ? '' : `<div class="wv-tag">${esc(s._copy('world_unaffiliated'))}</div>`}${search}${rows}${more}
      <div class="wv-src">${csrc}${src}${also}</div></div>`;
  }

  // ── 🗻 THE SPINNING PYRAMID (mig 5275; owner 12/02 "why are we not listing clubs/teams like we do for usa in other
  // country pyramids?" · "we know it will be big … that is why we made it 3d"). The same PyramidSolid the USA uses,
  // handed rows straight from the data: one row per level, men's leagues on the face (side 0), women's on the back
  // (side 2), every league a table of its clubs (a club the list ties to no league row: a table under the list's own
  // wording). A banner over each side's top level, the crown over the apex.
  _rows() {
    const s = this.screen, d = this.data, rows = [], banners = new Map();
    const genders = this._shown();
    const levels = [...new Set(d.leagues.map((l) => l.level))].sort((a, b) => a - b);
    const slot = { men: 0, women: 2 };
    levels.forEach((lv, i) => {
      const row = { kind: 'pro', level: i, num: lv, cells: [] };
      for (const g of genders) {
        const here = this._leagues(g).filter((l) => l.level === lv);
        const cs = this._clubs(g).filter((c) => c.level === lv);
        const by = new Map();
        for (const c of cs) { const k = c.league != null ? `l${c.league}` : `t${c.league_text || ''}`; if (!by.has(k)) by.set(k, []); by.get(k).push(c.name); }
        const tables = here.map((l) => ({ name: l.name, teams: by.get(`l${l.id}`) || [], rows: [], node: null }));
        for (const [k, teams] of by) if (k[0] === 't') tables.push({ name: k.slice(1) || s._copy('world_clubs_other'), teams, rows: [], node: null });
        if (!tables.length) continue;
        const n = tables.reduce((a, t) => a + t.teams.length, 0);
        row.cells.push({ slot: slot[g], key: `${g}-${lv}`, title: tables.length === 1 ? tables[0].name : '', level: i, num: lv, y0: 0, tables,
          sub: n ? s._copy(tables.length > 1 ? 'shape_solid_tables' : 'shape_solid_clubs', { t: tables.length, n }) : '' });
        const b = banners.get(g) || { first: row.cells[row.cells.length - 1], leagues: 0, clubs: 0, levels: 0 };
        b.leagues += tables.length; b.clubs += n; b.levels += 1; banners.set(g, b);
      }
      if (row.cells.length) rows.push(row);
    });
    rows.forEach((r, i) => { r.level = i; r.cells.forEach((c) => { c.level = i; }); });
    for (const [g, b] of banners) b.first.banner = s._copy('world_side_header', { side: s._copy(`world_${g}`), leagues: b.leagues, clubs: b.clubs.toLocaleString(), levels: b.levels });
    const all = [...banners.values()];
    this._crown = [s._copy('world_crown', { country: d.country, levels: rows.length, leagues: all.reduce((a, b) => a + b.leagues, 0), clubs: all.reduce((a, b) => a + b.clubs, 0).toLocaleString() })];
    this._sidesOn = genders.map((g) => ({ g, slot: slot[g] }));
    return rows;
  }

  mount(root) {
    this.unmount();
    const box = root.querySelector('.wv3');
    if (!box || !window.PyramidSolid) return;
    const s = this.screen, stage = box.querySelector('.sh-stage');
    this._rowsNow = this._rows();
    if (!this._rowsNow.length) return;
    if (this.side == null || !this._sidesOn.some((x) => x.slot === this.side)) this.side = this._sidesOn[0].slot;
    this._solid = new PyramidSolid(stage, this._rowsNow, 4, {
      level: (n) => s._copy('shape_level', { n }),
      head: [],
      crown: this._crown,
      onMove: () => {},
      onPick: (cell) => { this.side = cell.slot; this.row = cell.level; this._rail(box); this._solid.focus(cell.slot, [cell.level]); },
    }, { edges: [], colors: {} });
    this._rail(box);
    box.onclick = (e) => {
      const b = e.target.closest('[data-w3]');
      if (!b || !this._solid) return;
      const k = b.dataset.w3;
      if (k === 'side') { this.side = Number(b.dataset.slot); this.row = null; this._solid.focus(this.side); }
      else if (k === 'row') { this.row = Number(b.dataset.row); this._solid.focus(this.side, [this.row]); }
      else if (k === 'fit') { this.row = null; this._solid.fit(); }
      else if (k === 'in' || k === 'out') this._solid.zoomBy(k === 'in' ? 1.25 : 0.8);
      this._rail(box);
    };
    this._solid.start().then(() => { if (this._solid) this._solid.fit(); });
  }

  unmount() { if (this._solid) { this._solid.dispose(); this._solid = null; } }

  // the rail on the right, as on the USA's: Men / Women, the picked side's levels, Whole pyramid, zoom
  _rail(box) {
    const s = this.screen, esc = (t) => s.escapeHtml(t == null ? '' : String(t)), r = box.querySelector('.sh-rail');
    if (!r) return;
    const lvs = (slot) => this._rowsNow.filter((row) => row.cells.some((c) => c.slot === slot))
      .map((row) => `<button class="lv ${this.row === row.level ? 'on' : ''}" data-w3="row" data-row="${row.level}">${esc(row.num)}</button>`).join('');
    // Whole pyramid first (owner 12/02 "put whole pyramind pill at top")
    r.innerHTML = `<button class="all" data-w3="fit">${esc(s._copy('shape_rail_all'))}</button>` + this._sidesOn.map((x) => `<button class="lg ${x.slot === this.side ? 'on' : ''}" data-w3="side" data-slot="${x.slot}">${esc(s._copy(`world_${x.g}`))}</button>`
      + (x.slot === this.side ? `<div class="lvs"><span class="h">${esc(s._copy('shape_rail_levels'))}</span>${lvs(x.slot)}</div>` : '')).join('')
      + `      <div class="zm"><button data-w3="out" title="${esc(s._copy('zoom_out'))}">−</button><button data-w3="in" title="${esc(s._copy('zoom_in'))}">+</button></div>
      <div class="hint">${esc(s._copy('world_hint_3d'))}</div>`;
  }

  // Clubs: one level — a box per league with its clubs (A–Z); clubs the list ties to no league row go under the
  // list's own wording, or "Other"
  _clubLevel(lv, here, top) {
    const s = this.screen, esc = (t) => s.escapeHtml(t == null ? '' : String(t));
    const box = (title, cs) => `<div class="wv-lb"><h6>${esc(title)}<small>${esc(s._copy('world_clubs_n', { n: cs.length }))}</small></h6><ul>${cs
      .map((c) => `<li data-n="${esc(`${c.name} ${c.nick || ''}`.toLowerCase())}"${c.wiki ? ` title="${esc(c.wiki)}"` : ''}>${esc(c.name)}${c.nick ? `<small>${esc(c.nick)}</small>` : ''}</li>`).join('')}</ul></div>`;
    const boxes = here.filter((l) => this._byLeague.has(l.id)).map((l) => box(l.name, this._byLeague.get(l.id)));
    const loose = new Map();
    for (const c of this._clubs(this.gender)) if (c.level === lv && c.league == null) {
      const k = c.league_text || s._copy('world_clubs_other');
      if (!loose.has(k)) loose.set(k, []); loose.get(k).push(c);
    }
    for (const [k, cs] of loose) boxes.push(box(k, cs));
    return `<div class="wv-lv${top ? ' top' : ''}"><div class="wv-n">${esc(s._copy('world_level', { n: lv }))}</div>
      <div class="wv-row"><div class="wv-cl">${boxes.join('')}</div></div></div>`;
  }

  // the club search: hide clubs that don't match, then empty boxes and levels
  filter(q) {
    this.q = q;
    const t = q.trim().toLowerCase();
    this.screen.findAll('.wv').forEach((root) => this._filterIn(root, t));
  }
  _filterIn(root, t) {
    root.querySelectorAll('.wv-lb li').forEach((li) => { li.hidden = !!t && !li.dataset.n.includes(t); });
    root.querySelectorAll('.wv-lb').forEach((b) => { b.hidden = !!t && !b.querySelector('li:not([hidden])'); });
    root.querySelectorAll('.wv-lv').forEach((v) => { v.hidden = !!t && !v.querySelector('.wv-lb:not([hidden])'); });
  }
}

window.PyramidCountryPicker = PyramidCountryPicker;
window.PyramidWorldView = PyramidWorldView;
