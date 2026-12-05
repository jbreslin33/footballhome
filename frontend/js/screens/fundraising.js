// FundraisingScreen — #fundraising: the club's fundraising projects (mig 5413).
//
// Top-level 🎗️ Fundraising group (admins).  A pill per project plus "All
// projects" (one card each: status, where, next date, money).  An open
// project shows its details (status, where, how often, next date, goal,
// notes — saved as each field changes) and three lists: ☑️ To do, 💵 Money
// in, 💸 Money out.  A ticked money line is money actually in / paid;
// unticked = expected.  Words = message_templates kind=fundraising.
//
//   GET  /api/fundraising/board
//   POST /api/fundraising/project          { id?, name, … }
//   POST /api/fundraising/project/archive  { id }
//   POST /api/fundraising/item             { project_id, kind, label, amount? }
//   POST /api/fundraising/item/tick        { id, on }
//   POST /api/fundraising/item/delete      { id }
class FundraisingScreen extends Screen {
  constructor(navigation, auth) {
    super(navigation, auth);
    this.board = null;
    this.projectId = null;   // null → All projects
    this.error = null;
  }

  render() {
    const div = document.createElement('div');
    div.className = 'screen';
    div.innerHTML = `
      <style>
        .fr-pill { padding:5px 12px; border-radius:999px; cursor:pointer; font-weight:700; font-size:0.82rem; min-height:0; min-width:0;
                   border:1px solid var(--border-color); background:var(--bg-secondary); color:var(--text-primary); white-space:nowrap; }
        .fr-pill.on { background:var(--primary-color); color:#fff; border-color:transparent; }
        .fr-card { border:1px solid var(--border-color); border-radius:var(--radius-md); background:var(--bg-secondary); padding:var(--space-3); }
        .fr-grid { display:grid; grid-template-columns:repeat(auto-fill, minmax(260px, 1fr)); gap:var(--space-3); }
        .fr-open { cursor:pointer; }
        .fr-fields { display:grid; grid-template-columns:repeat(auto-fit, minmax(170px, 1fr)); gap:8px; margin:10px 0; }
        .fr-fields label { display:flex; flex-direction:column; gap:3px; font-size:0.72rem; opacity:0.9; }
        .fr-in { font-size:0.9rem; padding:6px 8px; border-radius:6px; border:1px solid var(--border-color);
                 background:var(--bg-primary, transparent); color:var(--text-primary); min-width:0; width:100%; box-sizing:border-box; }
        .fr-line { display:flex; align-items:center; gap:8px; padding:6px 0; border-top:1px solid var(--border-color); }
        .fr-line.done .fr-label { opacity:0.55; text-decoration:line-through; }
        .fr-label { flex:1 1 auto; min-width:0; overflow-wrap:anywhere; }
        .fr-x { border:none; background:transparent; color:var(--text-primary); opacity:0.5; cursor:pointer; min-height:0; min-width:0; padding:2px 6px; }
        .fr-add { display:flex; gap:6px; padding-top:8px; border-top:1px solid var(--border-color); }
        .fr-btn { padding:6px 12px; border-radius:8px; cursor:pointer; font-weight:700; font-size:0.8rem; min-height:0; min-width:0;
                  border:1px solid var(--primary-color); background:var(--primary-color); color:#fff; }
        .fr-chip { font-size:0.74rem; padding:2px 8px; border-radius:999px; border:1px solid var(--border-color); white-space:nowrap; }
        .fr-money { font-variant-numeric:tabular-nums; white-space:nowrap; }
      </style>
      <div id="fr-body" style="padding: var(--space-4); max-width: 1100px; margin: 0 auto;"></div>
    `;
    this.element = div;
    this._wire();
    return div;
  }

  onEnter() {
    this.error = null;
    this._render();
    if (window.MessageCopy) MessageCopy.load(this.auth).then(() => this._render()).catch(() => {});
    this._load();
  }

  // ── data ──────────────────────────────────────────────────────────────
  async _json(url, options = {}) {
    const headers = { ...(options.headers || {}) };
    if (options.body) headers['Content-Type'] = 'application/json';
    const res = await this.auth.fetch(url, { ...options, headers });
    const body = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(body.error || `HTTP ${res.status}`);
    return body;
  }

  async _load() {
    try {
      this.board = await this._json('/api/fundraising/board');
      this.error = null;
    } catch (err) {
      console.error('[fundraising] load failed:', err);
      this.error = err.message || 'Could not load fundraising.';
    }
    this._render();
  }

  async _post(path, payload) {
    try {
      const out = await this._json(`/api/fundraising/${path}`, { method: 'POST', body: JSON.stringify(payload) });
      this.error = null;
      return out;
    } catch (err) {
      console.error(`[fundraising] ${path} failed:`, err);
      this.error = err.message || 'Could not save.';
      return null;
    }
  }

  _copy(tier, tokens, fallback) {
    return (window.MessageCopy && MessageCopy.block('fundraising', tier, tokens)) || fallback;
  }

  _project(id) { return (this.board?.projects || []).find(p => p.id === id) || null; }

  static money(cents) {
    const n = (cents || 0) / 100;
    return (n < 0 ? '−$' : '$') + Math.abs(n).toLocaleString('en-US', { minimumFractionDigits: n % 1 ? 2 : 0, maximumFractionDigits: 2 });
  }

  // Money actually in − paid (ticked lines), and with the expected lines too.
  _totals(p) {
    let soFar = 0, expected = 0, todo = 0, todoDone = 0;
    for (const i of p.items) {
      if (i.kind === 'todo') { todo++; if (i.done) todoDone++; continue; }
      const amt = (i.amount_cents || 0) * (i.kind === 'cost' ? -1 : 1);
      expected += amt;
      if (i.done) soFar += amt;
    }
    return { soFar, expected, todo, todoDone, hasMoney: p.items.some(i => i.kind !== 'todo') };
  }

  // ── events ────────────────────────────────────────────────────────────
  _wire() {
    this.element.addEventListener('click', async (e) => {
      const t = (sel) => e.target.closest(sel);
      let el;
      if ((el = t('[data-fr-x]')))       { e.stopPropagation(); if (await this._post('item/delete', { id: Number(el.dataset.frX) })) await this._load(); else this._render(); return; }
      if ((el = t('[data-fr-add]')))     { this._addLine(el.dataset.frAdd); return; }
      if ((el = t('[data-fr-new]')))     { this._newProject(); return; }
      if ((el = t('[data-fr-archive]'))) { this._archive(); return; }
      if ((el = t('[data-fr-project]'))) { this.projectId = Number(el.dataset.frProject) || null; this._render(); return; }
    });
    this.element.addEventListener('change', async (e) => {
      let el;
      if ((el = e.target.closest('[data-fr-tick]'))) {
        await this._post('item/tick', { id: Number(el.dataset.frTick), on: el.checked });
        await this._load();
        return;
      }
      if ((el = e.target.closest('[data-fr-field]')) && this.projectId) {
        const ok = await this._post('project', { id: this.projectId, [el.dataset.frField]: el.value });
        if (ok) await this._load(); else this._render();
      }
    });
    this.element.addEventListener('keydown', (e) => {
      if (e.key !== 'Enter') return;
      const row = e.target.closest('[data-fr-addrow]');
      if (row) { e.preventDefault(); this._addLine(row.dataset.frAddrow); }
    });
  }

  async _addLine(kind) {
    const row = this.element.querySelector(`[data-fr-addrow="${kind}"]`);
    if (!row || !this.projectId) return;
    const label = row.querySelector('[data-fr-new-label]').value.trim();
    const amountEl = row.querySelector('[data-fr-new-amount]');
    if (!label) return;
    const ok = await this._post('item', { project_id: this.projectId, kind, label, amount: amountEl ? amountEl.value.trim() : '' });
    if (ok) await this._load(); else this._render();
    const again = this.element.querySelector(`[data-fr-addrow="${kind}"] [data-fr-new-label]`);
    if (again) again.focus();
  }

  async _newProject() {
    const name = (window.prompt(this._copy('new_name', {}, 'Name of the new project')) || '').trim();
    if (!name) return;
    const out = await this._post('project', { name });
    if (out && out.id) this.projectId = out.id;
    await this._load();
  }

  async _archive() {
    const p = this._project(this.projectId);
    if (!p) return;
    if (!window.confirm(this._copy('archive_ask', { name: p.name }, `Archive ${p.name}? It leaves this page.`))) return;
    if (await this._post('project/archive', { id: p.id })) this.projectId = null;
    await this._load();
  }

  // ── render ────────────────────────────────────────────────────────────
  _render() {
    const body = this.element && this.element.querySelector('#fr-body');
    if (!body) return;
    if (this.error && !this.board) { body.innerHTML = `<div class="empty-state">${this.escapeHtml(this.error)}</div>`; return; }
    if (!this.board) { body.innerHTML = '<div class="empty-state">Loading…</div>'; return; }
    const esc = (s) => this.escapeHtml(String(s ?? ''));
    const projects = this.board.projects;
    if (this.projectId && !this._project(this.projectId)) this.projectId = null;
    const open = this._project(this.projectId);

    const pills = `
      <div style="display:flex; flex-wrap:wrap; gap:6px; margin-bottom:var(--space-3);">
        <button type="button" class="fr-pill ${open ? '' : 'on'}" data-fr-project="0">${esc(this._copy('all', {}, 'All projects'))}</button>
        ${projects.map(p => `<button type="button" class="fr-pill ${open && open.id === p.id ? 'on' : ''}" data-fr-project="${p.id}">${esc(p.icon)} ${esc(p.name)}</button>`).join('')}
        <button type="button" class="fr-pill" data-fr-new style="border-style:dashed;">${esc(this._copy('add_project', {}, '＋ Project'))}</button>
      </div>`;
    const err = this.error ? `<div style="color:#ef4444; font-size:0.85rem; margin-bottom:8px;">${esc(this.error)}</div>` : '';
    body.innerHTML = pills + err + (open ? this._projectHtml(open, esc) : `<div class="fr-grid">${projects.map(p => this._cardHtml(p, esc)).join('')}</div>`);
  }

  _status(code) { return (this.board.statuses || []).find(s => s.code === code) || { icon: '', label: code }; }

  _moneyLine(p, esc) {
    const t = this._totals(p);
    const bits = [];
    if (t.hasMoney) {
      bits.push(`<b class="fr-money">${esc(this._copy('so_far', { net: FundraisingScreen.money(t.soFar) }, `Net so far ${FundraisingScreen.money(t.soFar)}`))}</b>`);
      bits.push(`<span class="fr-money" style="opacity:0.75;">${esc(this._copy('expected', { net: FundraisingScreen.money(t.expected) }, `expected ${FundraisingScreen.money(t.expected)}`))}</span>`);
    }
    if (p.goal_cents != null) bits.push(`<span class="fr-chip fr-money">${esc(this._copy('goal_chip', { goal: FundraisingScreen.money(p.goal_cents) }, `goal ${FundraisingScreen.money(p.goal_cents)}`))}</span>`);
    if (t.todo) bits.push(`<span class="fr-chip">☑️ ${esc(this._copy('todo_count', { done: t.todoDone, total: t.todo }, `${t.todoDone} of ${t.todo} done`))}</span>`);
    return bits.length ? `<div style="display:flex; flex-wrap:wrap; align-items:center; gap:8px; font-size:0.82rem; margin-top:8px;">${bits.join('')}</div>` : '';
  }

  static dateLabel(iso) {
    if (!iso) return '';
    const d = new Date(`${iso}T12:00:00`);
    return isNaN(d) ? iso : d.toLocaleDateString('en-US', { weekday: 'short', month: 'short', day: 'numeric', year: 'numeric' });
  }

  _cardHtml(p, esc) {
    const s = this._status(p.status);
    const facts = [p.venue && `📍 ${esc(p.venue)}`, p.cadence && `🔁 ${esc(p.cadence)}`, p.next_date && `📅 ${esc(FundraisingScreen.dateLabel(p.next_date))}`].filter(Boolean);
    return `
      <div class="fr-card fr-open" data-fr-project="${p.id}">
        <div style="display:flex; align-items:center; gap:8px;">
          <span style="font-size:1.5rem;">${esc(p.icon)}</span>
          <b style="flex:1 1 auto; min-width:0;">${esc(p.name)}</b>
          <span class="fr-chip">${esc(s.icon)} ${esc(s.label)}</span>
        </div>
        ${p.summary ? `<div style="font-size:0.85rem; opacity:0.85; margin-top:6px;">${esc(p.summary)}</div>` : ''}
        ${facts.length ? `<div style="font-size:0.8rem; opacity:0.8; margin-top:6px; display:flex; flex-wrap:wrap; gap:4px 12px;">${facts.map(f => `<span>${f}</span>`).join('')}</div>` : ''}
        ${this._moneyLine(p, esc)}
      </div>`;
  }

  _projectHtml(p, esc) {
    const field = (key, label, value, type = 'text') => `
      <label>${esc(label)}<input class="fr-in" type="${type}" data-fr-field="${key}" value="${esc(value ?? '')}"></label>`;
    const list = (kind, title) => {
      const money = kind !== 'todo';
      const rows = p.items.filter(i => i.kind === kind);
      const sum = rows.reduce((a, i) => a + (i.amount_cents || 0), 0);
      return `
        <div class="fr-card">
          <div style="display:flex; align-items:baseline; gap:8px; margin-bottom:6px;">
            <b style="flex:1 1 auto;">${esc(title)}</b>
            ${money && rows.length ? `<span class="fr-money" style="font-size:0.85rem;">${esc(FundraisingScreen.money(sum))}</span>` : ''}
          </div>
          ${rows.map(i => `
            <div class="fr-line ${i.done ? 'done' : ''}">
              <input type="checkbox" data-fr-tick="${i.id}" ${i.done ? 'checked' : ''} style="width:18px; height:18px; flex:0 0 auto;">
              <span class="fr-label">${esc(i.label)}</span>
              ${money ? `<span class="fr-money">${i.amount_cents != null ? esc(FundraisingScreen.money(i.amount_cents)) : ''}</span>` : ''}
              <button type="button" class="fr-x" data-fr-x="${i.id}" title="Remove" aria-label="Remove">✕</button>
            </div>`).join('')}
          <div class="fr-add" data-fr-addrow="${kind}">
            <input class="fr-in" data-fr-new-label placeholder="${esc(this._copy('add_line', {}, 'Add a line…'))}">
            ${money ? `<input class="fr-in" data-fr-new-amount inputmode="decimal" placeholder="${esc(this._copy('amount', {}, '$'))}" style="flex:0 0 90px; width:90px;">` : ''}
            <button type="button" class="fr-btn" data-fr-add="${kind}">＋</button>
          </div>
        </div>`;
    };
    return `
      <div class="fr-card" style="margin-bottom:var(--space-3);">
        <div style="display:flex; align-items:center; gap:8px; flex-wrap:wrap;">
          <span style="font-size:1.6rem;">${esc(p.icon)}</span>
          <input class="fr-in" data-fr-field="name" value="${esc(p.name)}" style="flex:1 1 200px; font-weight:800; font-size:1.05rem;">
          <select class="fr-in" data-fr-field="status" style="flex:0 0 auto; width:auto;">
            ${(this.board.statuses || []).map(s => `<option value="${esc(s.code)}" ${s.code === p.status ? 'selected' : ''}>${esc(s.icon)} ${esc(s.label)}</option>`).join('')}
          </select>
        </div>
        <div class="fr-fields">
          ${field('venue', this._copy('venue', {}, 'Where'), p.venue)}
          ${field('cadence', this._copy('cadence', {}, 'How often'), p.cadence)}
          ${field('next_date', this._copy('next_date', {}, 'Next date'), p.next_date, 'date')}
          ${field('goal', this._copy('goal', {}, 'Goal $'), p.goal_cents != null ? (p.goal_cents / 100) : '')}
        </div>
        <label style="display:flex; flex-direction:column; gap:3px; font-size:0.72rem;">${esc(this._copy('notes', {}, 'Notes'))}
          <textarea class="fr-in" data-fr-field="notes" rows="3">${esc(p.notes ?? '')}</textarea></label>
        ${this._moneyLine(p, esc)}
      </div>
      <div class="fr-grid" style="grid-template-columns:repeat(auto-fit, minmax(280px, 1fr));">
        ${list('todo', this._copy('todo', {}, '☑️ To do'))}
        ${list('income', this._copy('income', {}, '💵 Money in'))}
        ${list('cost', this._copy('cost', {}, '💸 Money out'))}
      </div>
      <div style="display:flex; align-items:center; gap:12px; flex-wrap:wrap; margin-top:var(--space-3); font-size:0.78rem; opacity:0.75;">
        <span style="flex:1 1 auto;">${esc(this._copy('tick_hint', {}, 'Tick a money line once the money is actually in (or paid).'))}</span>
        <button type="button" class="fr-pill" data-fr-archive>${esc(this._copy('archive', {}, 'Archive project'))}</button>
      </div>`;
  }
}
