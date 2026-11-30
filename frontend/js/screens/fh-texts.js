// FhTextsScreen — 📱 #fh-texts (mig 5143): every text to and from the club's Twilio number,
// one conversation per phone number, newest first. Owner 2026-11-30: "if someone texts it i need
// to see it in todo at top right? and take me to a page with all fh messages right?" — a text in
// makes a "📱 Texts to answer" to-do (DB trigger) whose ➡ Open lands on #fh-texts/<10 digits>,
// that conversation opened.
//
//   GET /api/fh-texts → {number, messages:[{id, dir, at, digits, name, person_id, body, status, opt_out}]}
//
// Words: message_templates kind 'fh_texts'.
class FhTextsScreen extends Screen {
  constructor(navigation, auth) {
    super(navigation, auth);
    this.data = null;
    this.error = null;
    this.filter = 'all';    // all | in
    this.open = null;       // digits of the opened conversation
  }

  _copy(tier, tokens = {}, fb = '') {
    return (window.MessageCopy && MessageCopy.has('fh_texts', tier)) ? MessageCopy.block('fh_texts', tier, tokens) : fb;
  }
  _fmtPhone(d) { d = String(d || ''); return d.length === 10 ? `(${d.slice(0, 3)}) ${d.slice(3, 6)}-${d.slice(6)}` : d; }
  _when(iso) {
    const d = new Date(iso);
    if (isNaN(d)) return '';
    return d.toLocaleString([], { month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit' });
  }

  render() {
    const div = document.createElement('div');
    div.className = 'screen screen-fh-texts';
    div.innerHTML = `
      <style>
        .ft-chip { padding:4px 12px; border-radius:999px; cursor:pointer; font-size:0.8rem; font-weight:700;
                   border:1px solid var(--border-color); background:var(--bg-secondary); color:var(--text-primary); }
        .ft-chip.on { background:var(--primary-color); color:#fff; border-color:transparent; }
        .ft-thread { border:1px solid var(--border-color); border-radius:10px; margin-bottom:8px; overflow:hidden; }
        .ft-head { display:flex; gap:10px; align-items:baseline; padding:10px 12px; cursor:pointer; }
        .ft-head:hover { background:var(--bg-secondary); }
        .ft-name { font-weight:700; }
        .ft-num { opacity:0.65; font-size:0.85rem; }
        .ft-last { flex:1; min-width:0; opacity:0.8; font-size:0.88rem; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
        .ft-time { opacity:0.6; font-size:0.78rem; white-space:nowrap; }
        .ft-dot { width:8px; height:8px; border-radius:50%; background:#22c55e; flex:none; align-self:center; }
        .ft-msgs { padding:6px 12px 12px; display:flex; flex-direction:column; gap:6px; }
        .ft-msg { max-width:80%; padding:8px 11px; border-radius:12px; font-size:0.92rem; white-space:pre-wrap; word-break:break-word; }
        .ft-msg.in { align-self:flex-start; background:var(--bg-secondary); border:1px solid var(--border-color); }
        .ft-msg.out { align-self:flex-end; background:rgba(37,99,235,0.18); border:1px solid rgba(37,99,235,0.35); }
        .ft-meta { font-size:0.7rem; opacity:0.6; margin-top:3px; }
      </style>
      <div style="padding: var(--space-4); max-width: 820px; margin: 0 auto;">
        <div id="ft-intro" style="opacity:0.75; margin-bottom:var(--space-3);"></div>
        <div id="ft-pills" style="display:flex; gap:var(--space-1); margin-bottom:var(--space-3);"></div>
        <div id="ft-body"></div>
      </div>`;
    this.element = div;
    div.addEventListener('click', (e) => {
      const pill = e.target.closest('[data-ft-filter]');
      if (pill) { this.filter = pill.getAttribute('data-ft-filter'); this._render(); return; }
      const head = e.target.closest('[data-ft-open]');
      if (head) {
        const d = head.getAttribute('data-ft-open');
        this.open = this.open === d ? null : d;
        this._render();
      }
    });
    return div;
  }

  onEnter(params) {
    this.open = (params && params.entity) ? String(params.entity) : this.open;
    this._scrolledTo = null;
    this.error = null;
    this._render();
    Promise.resolve(window.MessageCopy ? MessageCopy.load(this.auth) : null).then(() => this._render());
    this._load();
  }

  async _load() {
    try {
      const res = await this.auth.fetch('/api/fh-texts');
      const d = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(d.error || `HTTP ${res.status}`);
      this.data = d;
    } catch (err) {
      this.error = err.message;
    }
    this._render();
  }

  // One conversation per number, the newest first (messages arrive newest first).
  _threads() {
    const by = new Map();
    for (const m of (this.data && this.data.messages) || []) {
      const key = m.digits || '?';
      if (!by.has(key)) by.set(key, { digits: key, name: null, msgs: [], hasIn: false });
      const t = by.get(key);
      t.msgs.push(m);
      if (!t.name && m.name) t.name = m.name;
      if (m.dir === 'in') t.hasIn = true;
    }
    return [...by.values()];
  }

  _render() {
    if (!this.element) return;
    const esc = (s) => this.escapeHtml(s == null ? '' : String(s));
    const num = this.data && this.data.number ? this._fmtPhone(String(this.data.number).replace(/\D/g, '').slice(-10)) : '';
    this.element.querySelector('#ft-intro').textContent = this._copy('intro', { number: num }, '');
    this.element.querySelector('#ft-pills').innerHTML = [['all', 'pill_all', 'All'], ['in', 'pill_in', 'Texted us']]
      .map(([k, tier, fb]) => `<button type="button" class="ft-chip ${this.filter === k ? 'on' : ''}" data-ft-filter="${k}">${esc(this._copy(tier, {}, fb))}</button>`).join('');
    const body = this.element.querySelector('#ft-body');
    if (this.error) { body.innerHTML = `<div style="color:#ef4444;">⚠ ${esc(this.error)}</div>`; return; }
    if (!this.data) { body.innerHTML = '<div style="opacity:0.6;">Loading…</div>'; return; }
    let threads = this._threads();
    if (this.filter === 'in') threads = threads.filter(t => t.hasIn || t.digits === this.open);
    if (!threads.length) { body.innerHTML = `<div style="opacity:0.6;">${esc(this._copy('empty', {}, 'No texts yet.'))}</div>`; return; }
    body.innerHTML = threads.map(t => {
      const last = t.msgs[0];
      const opened = this.open === t.digits;
      const msgs = opened ? `<div class="ft-msgs">${t.msgs.slice().reverse().map(m => `
          <div class="ft-msg ${m.dir === 'in' ? 'in' : 'out'}">${esc(m.body)}
            <div class="ft-meta">${esc(m.dir === 'in' ? this._copy('in', {}, 'them') : this._copy('out', {}, 'FH'))} · ${esc(this._when(m.at))}${m.dir !== 'in' && m.status ? ' · ' + esc(m.status) : ''}${m.opt_out ? ' · ' + esc(m.opt_out) : ''}</div>
          </div>`).join('')}</div>` : '';
      return `<div class="ft-thread" id="ft-${esc(t.digits)}">
        <div class="ft-head" data-ft-open="${esc(t.digits)}">
          ${last.dir === 'in' ? '<span class="ft-dot" title="last text was from them"></span>' : ''}
          ${t.name ? `<span class="ft-name">${esc(t.name)}</span>` : ''}
          <span class="${t.name ? 'ft-num' : 'ft-name'}">${esc(this._fmtPhone(t.digits))}</span>
          <span class="ft-last">${opened ? '' : esc(last.body)}</span>
          <span class="ft-time">${esc(this._when(last.at))}</span>
        </div>${msgs}
      </div>`;
    }).join('');
    if (this.open) {
      const el = this.element.querySelector(`#ft-${CSS.escape(this.open)}`);
      if (el && !this._scrolledTo) { this._scrolledTo = this.open; el.scrollIntoView({ block: 'start' }); }
    }
  }
}
