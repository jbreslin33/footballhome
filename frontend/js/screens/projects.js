// projects.js — 🗂 #projects: the club's projects (mig 4102).
//
// A proposal asks for a yes; a project is a yes with a plan and things to do (James 11/30).  Same rows
// and renderer as #proposals (proposals.kind = 'project'), plus the project's ✅ to-do category drawn
// as a checklist above the plan:
//
//   To do                                   3 of 20 done
//   December 2026
//   ✓  Send the PLCB an advisory-opinion request …     due Dec 15
//   ○  Ramiro: 2027 rodeo dates …   overdue            due Dec 19   [✓ Done]
//
// The rows are person_todos, so ticking here and in the 🚦 band's ✅ To do is the same tick.  Only the
// viewer's own items get a button (POST /api/my/todos); anyone else's shows who holds it.
// Words: message_templates kind 'proposals' (projects_* / checklist / progress / due / tick …).
class ProjectsScreen extends ProposalsScreen {
  kind() { return 'project'; }
  route() { return 'projects'; }
  otherRoute() { return 'proposals'; }
  emptyTier() { return 'projects_empty'; }
  missingTier() { return 'projects_missing'; }

  wire(div) {
    const css = document.createElement('style');
    css.textContent = `
      .prj-top { display:flex; justify-content:space-between; align-items:baseline; gap:8px; flex-wrap:wrap; }
      .prj-bar { height:6px; border-radius:3px; background:var(--border-color, #374151); margin:6px 0 10px; overflow:hidden; }
      .prj-bar > i { display:block; height:100%; background:#22c55e; }
      .prj-month { font-weight:700; font-size:0.85rem; opacity:0.75; margin:12px 0 4px; }
      .prj-row { display:grid; grid-template-columns:minmax(0,1fr) auto; gap:8px; align-items:center; padding:4px 0; border-top:1px solid var(--border-color, #374151); }
      .prj-row.done .prj-text { opacity:0.55; text-decoration:line-through; }
      .prj-mark { font-weight:700; }
      .prj-title { font-weight:600; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
      .prj-body { font-size:0.88rem; opacity:0.85; margin-top:4px; overflow-wrap:anywhere; }
      .prj-side { display:flex; align-items:center; flex-wrap:wrap; gap:6px; font-size:0.8rem; margin-top:4px; }
      .prj-late { color:#f87171; font-weight:600; }
      .prj-who { font-size:0.8rem; opacity:0.7; }
      .prj-side button { padding:3px 10px; border-radius:6px; border:1px solid var(--border-color, #374151); background:transparent; color:inherit; cursor:pointer; font-weight:600; }`;
    div.prepend(css);
    div.querySelector('#prp-body').addEventListener('click', (e) => {
      const b = e.target.closest('[data-prj-tick]');
      if (b) { this._tick(Number(b.dataset.prjTick), b.dataset.prjDone === '1'); return; }
      const o = e.target.closest('[data-prj-more]');
      if (o) {
        const row = o.closest('.prj-row'), bodyEl = row && row.querySelector('.prj-body');
        if (!bodyEl) return;
        const show = bodyEl.hidden;
        bodyEl.hidden = !show;
        const caret = o.querySelector('.prj-caret'); if (caret) caret.textContent = show ? '▾' : '▸';
      }
    });
  }

  async load() {
    this.mine = new Set();
    if (this.code) {
      try { const my = await this._get('/api/my/todos'); (my.todos || []).forEach(t => this.mine.add(t.id)); }
      catch (_) { /* no buttons then; the list still shows */ }
    }
    return super.load();
  }

  beforeSections(p) {
    const list = p.checklist || [];
    if (!list.length) return '';
    const done = list.filter(t => t.done).length;
    const pct = Math.round((done / list.length) * 100);
    const fill = (tier, vars) => Object.entries(vars).reduce((s, [k, v]) => s.replaceAll(`{${k}}`, v), this._copy(tier));
    const today = new Date().toISOString().slice(0, 10);
    const holders = new Set(list.map(t => t.personId));
    const monthOf = (iso) => iso ? new Date(`${iso}T12:00:00`).toLocaleDateString(undefined, { month: 'long', year: 'numeric' }) : this._copy('no_date');
    const dayOf = (iso) => new Date(`${iso}T12:00:00`).toLocaleDateString(undefined, { month: 'short', day: 'numeric' });
    let month = null;
    const rows = list.map(t => {
      const m = monthOf(t.dueOn);
      const head = m !== month ? `<div class="prj-month">${this._esc(m)}</div>` : '';
      month = m;
      const late = !t.done && t.dueOn && t.dueOn < today;
      // mig 5205/5207 (owner 12/01 "just a title and open"): the row = the title; a tap on it unfolds
      // the body, who holds it, the due date / overdue and the tick.
      const tick = this.mine.has(t.id)
        ? `<button type="button" data-prj-tick="${t.id}" data-prj-done="${t.done ? '1' : '0'}">${this._esc(this._copy(t.done ? 'untick' : 'tick'))}</button>` : '';
      return `${head}<div class="prj-row${t.done ? ' done' : ''}">
          <div class="prj-text prj-title" data-prj-more="${t.id}" role="button" tabindex="0" style="grid-column:1 / -1; min-height:0; cursor:pointer;"><span class="prj-caret">▸</span> ${this._esc(t.title || t.body)}</div>
          <div class="prj-body" hidden style="grid-column:1 / -1;">
            ${t.title && t.title !== t.body ? `<div>${ProposalBody.inline(t.body)}</div>` : ''}
            ${holders.size > 1 || !this.mine.has(t.id) ? `<div class="prj-who">${this._esc(t.holder)}</div>` : ''}
            <div class="prj-side">${t.dueOn ? `<span>${this._esc(fill('due', { when: dayOf(t.dueOn) }))}</span>` : ''}${late ? `<span class="prj-late">${this._esc(this._copy('overdue'))}</span>` : ''}${tick}</div>
          </div>
        </div>`;
    }).join('');
    return `<div class="prp-card">
        <div class="prj-top"><div class="prp-head" style="margin:0;">${this._esc(this._copy('checklist'))}</div><div>${this._esc(fill('progress', { done, total: list.length }))}</div></div>
        <div class="prj-bar"><i style="width:${pct}%"></i></div>${rows}
      </div>
      <div class="prp-head" style="margin:var(--space-3) 0 8px;">${this._esc(this._copy('plan'))}</div>`;
  }

  async _tick(id, wasDone) {
    try {
      await this._post('/api/my/todos', { action: wasDone ? 'undo' : 'done', id });
      await this.load();
    } catch (err) {
      console.warn('[projects] tick failed:', err);
    }
  }

  async _post(url, payload) {
    const res = await this.auth.fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(payload) });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
    return data;
  }
}
