// AdPreviewScreen — Shows active Meta ads exactly as users see them
//
// mig 4150 (James 11/30): three pills — ● Live · 📝 Proposed · 🗂 Archived —
// one list at a time, and one-tap buttons on every card to move an ad
// between them (POST /api/ads/:adId/state).  ▶ Go live switches it on in
// Meta (spends, so it asks first, on the card); ⏸ Back to proposed and
// 🗂 Archive pause it (archive = paused + filed in FH, never Meta's ARCHIVED).
// FH drafts (GET /api/ads/drafts) sit under Proposed as "Draft, not in Meta
// yet"; they archive / restore in FH only (POST /api/ads/drafts/:id/state).
// Words: message_templates kind 'ads_ui'.
class AdPreviewScreen extends Screen {
  render() {
    const div = document.createElement('div');
    div.className = 'screen';
    div.innerHTML = `
      <div style="padding: var(--space-4);">
        <div id="ap-loading" style="text-align:center; padding: var(--space-6); opacity:0.6;">Loading ads…</div>
        <div id="ap-error"   style="display:none; color: var(--color-error); padding: var(--space-4); text-align:center;"></div>
        <div id="ap-empty"   style="display:none; text-align:center; padding: var(--space-6); opacity:0.6;">No ads found.</div>
        <div id="ap-pills"   style="display:none; gap: var(--space-2); margin-bottom: var(--space-4); flex-wrap:wrap;"></div>
        <div id="ap-list"    style="display:none; display: flex; flex-direction: column; gap: var(--space-5);"></div>
      </div>
    `;
    this.element = div;
    return div;
  }

  onEnter(params) {
    this.clubId   = params?.clubId;
    this.clubName = params?.clubName;
    this.allAds   = [];

    this.tab = 'live';
    this.drafts = [];
    this.confirming = null;   // the card id whose ▶ Go live is asking
    this.busy = null;         // the card id being switched
    this.element.addEventListener('click', e => {
      const pill = e.target.closest('.ap-pill');
      if (pill) { this.tab = pill.dataset.status; this.confirming = null; this.renderPills(); this.renderList(); return; }
      const jump = e.target.closest('.ap-jump');
      if (jump) { const el = this.find(`#ap-ad-${jump.dataset.id}`); if (el) el.scrollIntoView({ behavior: 'smooth', block: 'start' }); return; }
      const btn = e.target.closest('.ap-state');
      if (btn) { this.onStateButton(btn.dataset.kind, btn.dataset.id, btn.dataset.state, btn.dataset.confirmed === '1'); return; }
      if (e.target.closest('.ap-cancel')) { this.confirming = null; this.renderList(); }
    });

    this.loadAds();
  }

  async loadAds() {
    this.find('#ap-loading').style.display = 'block';
    this.find('#ap-error').style.display   = 'none';
    this.find('#ap-list').style.display    = 'none';
    this.find('#ap-pills').style.display   = 'none';
    this.find('#ap-empty').style.display   = 'none';

    try {
      // Live ads' numbers (GET /api/ads/live) load beside the creatives;
      // a failure there still shows every ad, just without stats.
      const livePromise = this.auth.fetch('/api/ads/live')
        .then(r => r.ok ? r.json() : [])
        .catch(() => []);
      if (window.MessageCopy) await MessageCopy.load(this.auth);
      const draftsPromise = this.auth.fetch('/api/ads/drafts')
        .then(r => r.ok ? r.json() : [])
        .catch(() => []);
      const res = await this.auth.fetch('/api/ads/preview');
      if (!res.ok) {
        // The backend passes Meta's own message through (e.g. the ad
        // account's rate limit) — show it, not a bare status code.
        const body = await res.json().catch(() => ({}));
        throw new Error(body.error || `HTTP ${res.status}`);
      }
      const ads = await res.json();
      this.liveStats = {};
      for (const row of (await livePromise) || []) this.liveStats[row.id] = row;
      this.drafts = (await draftsPromise) || [];

      this.find('#ap-loading').style.display = 'none';

      if (!ads.length && !this.drafts.length) {
        this.find('#ap-empty').style.display = 'block';
        return;
      }

      // Default sort: newest created first, regardless of status —
      // status filtering (below) is a separate axis from ordering.
      // Ads with no created_time (shouldn't normally happen) sort last.
      this.allAds = [...ads].sort((a, b) => {
        const ta = a.created_time ? Date.parse(a.created_time) : 0;
        const tb = b.created_time ? Date.parse(b.created_time) : 0;
        return tb - ta;
      });
      // Open on Live when something is live, else on Proposed.
      this.tab = this.allAds.some(a => this.stateOf(a) === 'live') ? 'live' : 'proposed';

      this.renderPills();
      this.renderList();
    } catch (err) {
      this.find('#ap-loading').style.display = 'none';
      this.find('#ap-error').style.display   = 'block';
      this.find('#ap-error').textContent     = `Failed to load ads: ${err.message}`;
    }
  }

  // Classify an ad by `effective_status` — the real delivery state Meta
  // computes from ad + adset + campaign together — rather than the ad's
  // own `status` field, which stays ACTIVE even when its adset or
  // campaign is paused (i.e. it isn't actually delivering). Falls back
  // to `status` only if Meta ever omits effective_status.
  // Bucket is what pills/filtering key off; label/color drive the badge.
  classify(ad) {
    const es = ad.effective_status || ad.status || 'OTHER';
    if (es === 'ACTIVE') {
      return { bucket: 'ACTIVE', label: '● LIVE', color: '#22c55e' };
    }
    if (es === 'PAUSED' || es === 'CAMPAIGN_PAUSED' || es === 'ADSET_PAUSED') {
      // Show *why* it's not delivering when it's not a plain ad-level pause.
      const reason = es === 'CAMPAIGN_PAUSED' ? 'CAMPAIGN PAUSED'
                   : es === 'ADSET_PAUSED'    ? 'ADSET PAUSED'
                   : 'PAUSED';
      return { bucket: 'PAUSED', label: `⏸ ${reason}`, color: '#f59e0b' };
    }
    if (['PENDING_REVIEW', 'PREAPPROVED', 'PENDING_BILLING_INFO', 'IN_PROCESS'].includes(es)) {
      return { bucket: 'PENDING', label: `🕓 ${es.replace(/_/g, ' ')}`, color: '#3b82f6' };
    }
    if (es === 'DISAPPROVED' || es === 'WITH_ISSUES') {
      return { bucket: 'ISSUES', label: `⚠ ${es.replace(/_/g, ' ')}`, color: '#ef4444' };
    }
    if (es === 'ARCHIVED' || es === 'DELETED') {
      return { bucket: 'ARCHIVED', label: `🗄 ${es}`, color: '#6b7280' };
    }
    return { bucket: 'OTHER', label: es, color: '#6b7280' };
  }

  _ui(tier, tokens) { return window.MessageCopy ? MessageCopy.block('ads_ui', tier, tokens || {}) : ''; }

  // A Meta ad's FH state.  Live = delivering (or switched on and back in
  // Meta's review after an edit); Archived = filed in FH (ad_preview_hidden);
  // Proposed = everything else (paused, pending, never launched).
  stateOf(ad) {
    const b = this.classify(ad).bucket;
    const live = b === 'ACTIVE' || (ad.status === 'ACTIVE' && ['PENDING', 'ISSUES'].includes(b));
    if (live) return 'live';
    return ad.hidden ? 'archived' : 'proposed';
  }

  // The cards in one pill: Meta ads in that state, plus drafts under
  // Proposed (status draft) and Archived (status archived).
  cardsFor(tab) {
    const meta = this.allAds.filter(a => this.stateOf(a) === tab).map(a => ({ kind: 'meta', ad: a }));
    const drafts = this.drafts
      .filter(d => (tab === 'proposed' && d.status === 'draft') || (tab === 'archived' && d.status === 'archived'))
      .map(d => ({ kind: 'draft', ad: this.draftAsAd(d) }));
    return tab === 'proposed' ? [...drafts, ...meta] : [...meta, ...drafts];
  }

  draftAsAd(d) {
    return { id: `draft-${d.id}`, draftId: d.id, draft: true, name: d.name, body: d.caption,
             image_url: d.image_url || '', cta: d.cta, created_time: d.created_time,
             status: 'DRAFT', effective_status: 'DRAFT', raw: d };
  }

  renderPills() {
    const pillsEl = this.find('#ap-pills');
    if (!pillsEl) return;
    const pills = [
      { key: 'live',     label: this._ui('pill_live') || '● Live',         color: '#22c55e' },
      { key: 'proposed', label: this._ui('pill_proposed') || '📝 Proposed', color: '#3b82f6' },
      { key: 'archived', label: this._ui('pill_archived') || '🗂 Archived', color: '#6b7280' },
    ];
    pillsEl.style.display = 'flex';
    pillsEl.innerHTML = pills.map(p => {
      const active = this.tab === p.key;
      const n = this.cardsFor(p.key).length;
      return `
        <button type="button" class="ap-pill" data-status="${p.key}" style="
          display:flex; align-items:center; gap:6px;
          padding: 6px 14px; border-radius: 999px; cursor:pointer;
          font-size:0.85rem; font-weight:600;
          border: 1px solid ${active ? p.color : 'var(--border-color)'};
          background: ${active ? p.color + '22' : 'transparent'};
          color: ${active ? p.color : 'var(--text-primary)'};
        ">${p.label} <span style="opacity:0.6;">${n}</span></button>`;
    }).join('');
  }

  // The buttons on one card: the other two states, one tap each.
  actionsFor(kind, ad) {
    const esc = t => String(t || '').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/"/g,'&quot;');
    const btn = (state, tier, fallback, primary) =>
      `<button type="button" class="ap-state btn ${primary ? 'btn-primary' : 'btn-secondary'}" data-kind="${kind}" data-id="${esc(kind === 'draft' ? ad.draftId : ad.id)}" data-state="${state}" style="font-size:0.75rem; padding:4px 12px; white-space:nowrap;">${esc(this._ui(tier) || fallback)}</button>`;
    const key = kind === 'draft' ? `draft-${ad.draftId}` : ad.id;
    if (this.busy === key) return `<span style="font-size:0.75rem; opacity:0.7;">${esc(this._ui('working') || 'Switching…')}</span>`;
    let buttons;
    if (kind === 'draft') {
      buttons = ad.raw.status === 'draft' ? btn('archived', 'btn_archive', '🗂 Archive') : btn('draft', 'btn_restore', '📝 Back to proposed');
    } else {
      const st = this.stateOf(ad);
      if (st === 'live') buttons = btn('proposed', 'btn_proposed', '⏸ Back to proposed') + btn('archived', 'btn_archive', '🗂 Archive');
      else if (st === 'proposed') buttons = btn('live', 'btn_live', '▶ Go live', true) + btn('archived', 'btn_archive', '🗂 Archive');
      else buttons = btn('live', 'btn_live', '▶ Go live', true) + btn('proposed', 'btn_restore', '📝 Back to proposed');
    }
    let confirm = '';
    if (this.confirming === key) {
      confirm = `<div style="flex-basis:100%; margin-top:8px; padding:10px 12px; border:1px solid #22c55e; border-radius:8px; font-size:0.82rem;">
          <div style="margin-bottom:8px;">${esc(this._ui('confirm_live', { name: ad.name }) || `Go live: ${ad.name}. This switches it on in Meta and starts spending now.`)}</div>
          <div style="display:flex; gap:8px; flex-wrap:wrap;">
            <button type="button" class="ap-state btn btn-primary" data-kind="meta" data-id="${esc(ad.id)}" data-state="live" data-confirmed="1" style="font-size:0.8rem; padding:5px 14px;">${esc(this._ui('confirm_yes') || '▶ Yes, go live')}</button>
            <button type="button" class="ap-cancel btn btn-secondary" style="font-size:0.8rem; padding:5px 14px;">${esc(this._ui('confirm_cancel') || 'Cancel')}</button>
          </div></div>`;
    }
    return `<div style="display:flex; gap:6px; flex-wrap:wrap; justify-content:flex-end;">${buttons}${confirm}</div>`;
  }

  async onStateButton(kind, id, state, confirmed) {
    const key = kind === 'draft' ? `draft-${id}` : id;
    if (kind === 'meta' && state === 'live' && !confirmed) { this.confirming = key; this.renderList(); return; }
    this.confirming = null;
    this.busy = key;
    this.renderList();
    try {
      const url = kind === 'draft' ? `/api/ads/drafts/${encodeURIComponent(id)}/state` : `/api/ads/${encodeURIComponent(id)}/state`;
      const res = await this.auth.fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ state }) });
      const data = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
      if (kind === 'draft') {
        const d = this.drafts.find(x => String(x.id) === String(id));
        if (d) d.status = state;
      } else {
        const ad = this.allAds.find(a => a.id === id);
        if (ad) {
          ad.hidden = state === 'archived';
          ad.status = state === 'live' ? 'ACTIVE' : 'PAUSED';
          ad.effective_status = state === 'live' ? 'ACTIVE' : 'PAUSED';
        }
      }
      this.busy = null;
      this.tab = kind === 'draft' ? (state === 'archived' ? 'archived' : 'proposed') : state;
      this.renderPills();
      this.renderList();
    } catch (err) {
      this.busy = null;
      this.renderList();
      const box = this.find('#ap-error');
      if (box) { box.style.display = 'block'; box.textContent = err.message || String(err); }
    }
  }

  // mig 5208 (James 12/01 "ads live should show how much spent in total in
  // all live ads at top but also each individual one under it and also
  // above each one"): Live opens on the total spent across every live ad
  // (since each started, plus 30 / 7 days), then one row per ad (tap →
  // its card); each card carries its own spend strip above it.
  spendOf(ad) {
    const st = this.liveStats && this.liveStats[ad.id];
    if (!st) return null;
    return { life: st.life?.spend || 0, month: st.month?.spend || 0, week: st.week?.spend || 0,
             budget: st.daily_budget_usd || 0, leads: st.fh?.life || 0,
             started: st.started ? new Date(st.started).toLocaleDateString('en-US', { month: 'short', day: 'numeric' }) : '' };
  }

  renderSpendSummary(cards) {
    const esc = t => String(t || '').replace(/&/g,'&amp;').replace(/</g,'&lt;');
    const money = n => '$' + (n || 0).toFixed(2);
    const rows = cards.map(c => ({ ad: c.ad, s: this.spendOf(c.ad) }))
      .sort((a, b) => (b.s?.life || 0) - (a.s?.life || 0));
    const t = rows.reduce((acc, r) => {
      if (r.s) { acc.life += r.s.life; acc.month += r.s.month; acc.week += r.s.week; acc.budget += r.s.budget; acc.leads += r.s.leads; }
      return acc;
    }, { life: 0, month: 0, week: 0, budget: 0, leads: 0 });
    const tok = { life: money(t.life), month: money(t.month), week: money(t.week), budget: money(t.budget), leads: t.leads, count: rows.length };
    const title = this._ui('spend_total_title', tok) || `💵 Spent on ${tok.count} live ads`;
    const sub   = this._ui('spend_total_sub', tok)   || `${tok.month} last 30 days · ${tok.week} last 7 days · ${tok.budget}/day now · ${tok.leads} leads in all`;
    const since = this._ui('spend_since', {}) || 'total';
    const list = rows.map(r => `
        <div class="ap-jump" data-id="${esc(r.ad.id)}" style="display:flex; justify-content:space-between; gap:10px; padding:6px 0; border-top:1px solid var(--border-color); cursor:pointer;">
          <span style="min-width:0; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">${esc(r.ad.name)}</span>
          <span style="white-space:nowrap; font-variant-numeric:tabular-nums;">${r.s
            ? `<b>${money(r.s.life)}</b> <span style="opacity:0.6; font-size:0.75rem;">· ${money(r.s.month)} 30d</span>`
            : '<span style="opacity:0.5;">—</span>'}</span>
        </div>`).join('');
    return `
      <div style="max-width:400px; width:100%; margin:0 auto; border:1px solid var(--border-color); border-radius:8px; padding:12px; font-size:0.85rem;">
        <div style="display:flex; justify-content:space-between; align-items:baseline; gap:10px;">
          <span style="font-weight:600;">${esc(title)}</span>
          <span style="font-size:1.4rem; font-weight:700; font-variant-numeric:tabular-nums;">${tok.life}</span>
        </div>
        <div style="font-size:0.75rem; opacity:0.7; margin:2px 0 8px; text-align:right;">${esc(since)}</div>
        <div style="font-size:0.78rem; opacity:0.75; margin-bottom:8px;">${esc(sub)}</div>
        ${list}
      </div>`;
  }

  renderSpendStrip(ad) {
    const s = this.spendOf(ad);
    if (!s) return '';
    const money = n => '$' + (n || 0).toFixed(2);
    const tok = { life: money(s.life), month: money(s.month), week: money(s.week), started: s.started || '—' };
    const text = this._ui('spend_strip', tok) || `💵 ${tok.life} spent since ${tok.started} · ${tok.month} last 30 days · ${tok.week} last 7 days`;
    return `<div id="ap-ad-${String(ad.id).replace(/"/g,'')}" style="max-width:400px; width:100%; margin:0 auto -8px; padding:8px 12px; border-radius:8px; background:rgba(34,197,94,0.12); font-size:0.82rem; font-weight:600; font-variant-numeric:tabular-nums; scroll-margin-top:70px;">${String(text).replace(/&/g,'&amp;').replace(/</g,'&lt;')}</div>`;
  }

  renderList() {
    const list = this.find('#ap-list');
    if (!list) return;
    const cards = this.cardsFor(this.tab);
    const esc = t => String(t || '').replace(/&/g,'&amp;').replace(/</g,'&lt;');
    list.style.display = 'flex';
    let head = '';
    if (this.tab === 'live' && cards.length) head = this.renderSpendSummary(cards);
    const empty = this._ui(`empty_${this.tab}`) || { live: 'No ads are live right now.', proposed: 'Nothing proposed.', archived: 'Nothing archived.' }[this.tab];
    list.innerHTML = head + (cards.length
      ? cards.map(c => (this.tab === 'live' ? this.renderSpendStrip(c.ad) : '') + this.renderAdCard(c.ad,
          c.kind === 'meta' && this.stateOf(c.ad) === 'live' ? ((this.liveStats && this.liveStats[c.ad.id]) || null) : undefined,
          this.actionsFor(c.kind, c.ad))).join('')
      : `<div style="text-align:center; padding: var(--space-4); opacity:0.6;">${esc(empty)}</div>`);
    this.loadImages(list);
  }

  // What a draft shows besides its preview: who sees it, the budget, and
  // the lead form's words.
  renderDraftInfo(d) {
    const esc = t => String(t || '').replace(/&/g,'&amp;').replace(/</g,'&lt;');
    const budget = d.daily_budget_usd ? (this._ui('budget', { amount: Number(d.daily_budget_usd).toFixed(2) }) || `$${Number(d.daily_budget_usd).toFixed(2)}/day`) : '';
    return `
      <div style="border:1px dashed var(--border-color); border-radius:8px; padding:10px 12px; margin-bottom: var(--space-3); font-size:0.82rem;">
        <div style="font-weight:600; color:#3b82f6; margin-bottom:6px;">${esc(this._ui('draft_badge') || '📝 Draft, not in Meta yet')}</div>
        ${budget ? `<div><b>${esc(budget)}</b></div>` : ''}
        ${d.audience ? `<div style="opacity:0.85; margin-top:4px;"><span style="opacity:0.7;">${esc(this._ui('audience') || 'Who sees it')}:</span> ${esc(d.audience)}</div>` : ''}
        ${d.card_title ? `<div style="margin-top:8px;"><b>${esc(d.card_title)}</b><br>${esc(d.card_body)}</div>` : ''}
        ${d.thanks_title ? `<div style="margin-top:6px; opacity:0.85;"><b>${esc(d.thanks_title)}</b> ${esc(d.thanks_body)}</div>` : ''}
        <div style="margin-top:8px; font-size:0.75rem; opacity:0.7;">${esc(this._ui('draft_note') || '')}</div>
      </div>`;
  }

  // Ad images come through /api/ads/:adId/image, not fbcdn directly —
  // tracker blockers refuse fbcdn on a third-party page. Blob urls are
  // cached per ad so pill switches don't refetch.
  loadImages(list) {
    this.imageUrls = this.imageUrls || {};
    list.querySelectorAll('img[data-ad-image]').forEach(async (img) => {
      const id = img.dataset.adImage;
      try {
        if (!this.imageUrls[id]) {
          const res = await this.auth.fetch(`/api/ads/${id}/image`);
          if (!res.ok) throw new Error(`HTTP ${res.status}`);
          this.imageUrls[id] = URL.createObjectURL(await res.blob());
        }
        img.src = this.imageUrls[id];
      } catch (err) {
        img.onerror();
      }
    });
  }

  // Who the ad is shown to + its budget, then Meta's numbers per window
  // and our own leads/registrations (GET /api/ads/live).
  renderLiveStats(st) {
    if (!st) return `<div style="font-size:0.8rem; opacity:0.6; margin-bottom: var(--space-3);">Stats unavailable.</div>`;
    const money = n => '$' + (n || 0).toFixed(2);
    const int = n => Math.round(n || 0).toLocaleString('en-US');
    const pct = (a, b) => b ? (100 * a / b).toFixed(1) + '%' : '—';
    const per = (a, b) => b ? money(a / b) : '—';
    const gender = (st.genders || []).length === 1 ? (st.genders[0] === 1 ? 'Men' : 'Women') : 'Everyone';
    const esc = t => String(t || '').replace(/&/g,'&amp;').replace(/</g,'&lt;');
    const started = st.started ? new Date(st.started).toLocaleDateString('en-US', { month: 'short', day: 'numeric' }) : '';
    const cols = [['7 days', st.week, st.fh.week], ['30 days', st.month, st.fh.month], [started ? 'Since ' + started : 'Since start', st.life, st.fh.life]];
    const line = (label, f) => `<tr><td style="padding:3px 6px 3px 0; opacity:0.7;">${label}</td>${cols.map(c => `<td style="padding:3px 0 3px 8px; text-align:right; font-variant-numeric:tabular-nums;">${f(c[1], c[2])}</td>`).join('')}</tr>`;
    return `
      <div style="border:1px solid var(--border-color); border-radius:8px; padding:10px 12px; margin-bottom: var(--space-3); font-size:0.82rem;">
        <div style="display:flex; flex-wrap:wrap; gap:6px 14px; margin-bottom:8px;">
          <span><b>${money(st.daily_budget_usd)}</b>/day</span>
          <span>${gender} ${st.age_min}–${st.age_max}${st.age_max >= 65 ? '+' : ''}</span>
          <span style="opacity:0.8;">${esc(st.area)}</span>
        </div>
        <table style="width:100%; border-collapse:collapse;">
          <tr style="opacity:0.6; font-size:0.75rem;"><td></td>${cols.map(c => `<td style="text-align:right; padding-left:8px;">${c[0]}</td>`).join('')}</tr>
          ${line('Spent', s => money(s.spend))}
          ${line('People reached', s => int(s.reach))}
          ${line('Times shown', s => int(s.impressions))}
          ${line('Avg. views each', s => s.frequency ? s.frequency.toFixed(1) : '—')}
          ${line('Clicks', s => int(s.clicks))}
          ${line('Click rate', s => pct(s.clicks, s.impressions))}
          ${line('Leads', (s, l) => int(l))}
          ${line('Cost per lead', (s, l) => per(s.spend, l))}
        </table>
        <div style="margin-top:6px; font-size:0.75rem; opacity:0.7;">Registered in LeagueApps (all time): <b>${int(st.fh.registered)}</b> of ${int(st.fh.life)} leads</div>
      </div>`;
  }

  renderAdCard(ad, liveStats, actions) {
    const { bucket, label: statusLabel, color: statusColor } = this.classify(ad);

    // "NEW" badge: created in the last 7 days and bucketed PAUSED — every
    // ad starts PAUSED (see scripts/ads/create-ad.js) so this is a
    // heuristic for "never launched yet" rather than "we paused an old
    // one," not a real Meta status. A launched-then-repaused ad within 7
    // days would also get this badge; acceptable since the window is short.
    const createdMs = ad.created_time ? Date.parse(ad.created_time) : NaN;
    const isNew = bucket === 'PAUSED' && !isNaN(createdMs) && (Date.now() - createdMs) < 7 * 24 * 60 * 60 * 1000;
    const createdLabel = !isNaN(createdMs)
      ? new Date(createdMs).toLocaleDateString('en-US', { month: 'short', day: 'numeric', year: 'numeric' })
      : '';

    // Format body text: newlines → <br>, preserve emoji
    const bodyHtml = ad.body
      ? ad.body.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/\n/g,'<br>')
      : '';

    const ctaLabel = {
      SIGN_UP:       'Sign Up',
      LEARN_MORE:    'Learn More',
      APPLY_NOW:     'Apply Now',
      CONTACT_US:    'Contact Us',
      GET_QUOTE:     'Get Quote',
    }[ad.cta] || ad.cta || 'Sign Up';

    const draftImage = ad.draft
      ? (ad.image_url
          // The card's own shape (square or 4:5 — the feed shows both uncropped); the supporters press-release
          // poster is 4:5 and a square crop would cut its header and meeting line (12/03).
          ? `<div style="width:100%; overflow:hidden; background:#f0f2f5;"><img src="${String(ad.image_url).replace(/"/g, '&quot;')}" alt="Ad image" style="width:100%; height:auto; display:block;"></div>`
          : `<div style="width:100%; aspect-ratio:1/1; background:#0d2247; color:#fff; display:flex; align-items:center; justify-content:center; font-size:15px; opacity:0.85;">${(this._ui('no_photo') || 'Photo to come').replace(/</g,'&lt;')}</div>`)
      : null;
    const imageBlock = draftImage ? draftImage : ad.image_url
      ? `<div style="width:100%; aspect-ratio:1/1; overflow:hidden; background:#f0f2f5;">
           <img data-ad-image="${ad.id}" alt="Ad image"
             style="width:100%; height:100%; object-fit:cover; display:block;"
             onerror="this.style.display='none'; this.parentElement.innerHTML='<div style=&quot;display:flex;align-items:center;justify-content:center;height:200px;opacity:0.4;font-size:14px;&quot;>Image unavailable</div>';"
           />
         </div>`
      : `<div style="width:100%; height:200px; background:#f0f2f5; display:flex; align-items:center; justify-content:center; opacity:0.4; font-size:14px;">No image</div>`;

    const profileAvatar = `
      <div style="
        width:40px; height:40px; border-radius:50%;
        background: #fff;
        display:flex; align-items:center; justify-content:center;
        overflow:hidden; flex-shrink:0;
        border:1px solid #e4e6eb;
      "><img src="/images/teams/logos/lighthouse-1893.png" style="width:100%; height:100%; object-fit:contain;" onerror="this.outerHTML='⚽';"></div>`;

    const facebookMockup = `
      <!-- Facebook post mockup -->
      <div style="font-size:11px; font-weight:600; color:#65676b; margin-bottom:6px; text-transform:uppercase; letter-spacing:.05em;">📘 Facebook Feed</div>
      <div style="
        background: #fff;
        border-radius: 8px;
        overflow: hidden;
        box-shadow: 0 1px 3px rgba(0,0,0,0.25);
        font-family: -apple-system, 'Segoe UI', sans-serif;
        color: #050505;
        margin-bottom: var(--space-5);
      ">
        <div style="display:flex; align-items:center; gap:10px; padding:12px 12px 8px;">
          ${profileAvatar}
          <div style="flex:1; min-width:0;">
            <div style="font-weight:600; font-size:14px;">The Lighthouse 1893 Soccer Club</div>
            <div style="font-size:12px; color:#65676b;">Sponsored · <span style="font-size:11px;">🌐</span></div>
          </div>
          <div style="font-size:20px; color:#65676b;">···</div>
        </div>
        ${bodyHtml ? `<div style="padding:0 12px 10px; font-size:14px; line-height:1.5;">${bodyHtml}</div>` : ''}
        ${imageBlock}
        <div style="display:flex; align-items:center; justify-content:space-between; background:#f0f2f5; padding:10px 12px; gap:8px;">
          <div style="min-width:0; flex:1;">
            ${ad.link ? `<div style="font-size:11px; color:#65676b; text-transform:uppercase; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">${new URL(ad.link).hostname}</div>` : ''}
            ${ad.headline ? `<div style="font-size:14px; font-weight:600; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">${ad.headline}</div>` : ''}
          </div>
          <button style="background:#1877F2; color:#fff; border:none; border-radius:6px; padding:7px 14px; font-size:14px; font-weight:600; cursor:pointer; white-space:nowrap; flex-shrink:0;">${ctaLabel}</button>
        </div>
        <div style="padding:8px 12px; display:flex; gap:4px; border-top:1px solid #e4e6eb;">
          <button style="flex:1; background:none; border:none; color:#65676b; font-size:14px; font-weight:600; padding:6px; border-radius:6px; cursor:pointer;">👍 Like</button>
          <button style="flex:1; background:none; border:none; color:#65676b; font-size:14px; font-weight:600; padding:6px; border-radius:6px; cursor:pointer;">💬 Comment</button>
          <button style="flex:1; background:none; border:none; color:#65676b; font-size:14px; font-weight:600; padding:6px; border-radius:6px; cursor:pointer;">↗ Share</button>
        </div>
      </div>`;

    const instagramMockup = `
      <!-- Instagram feed mockup -->
      <div style="font-size:11px; font-weight:600; color:#65676b; margin-bottom:6px; text-transform:uppercase; letter-spacing:.05em;">📷 Instagram Feed</div>
      <div style="
        background: #fff;
        border-radius: 8px;
        overflow: hidden;
        box-shadow: 0 1px 3px rgba(0,0,0,0.25);
        font-family: -apple-system, 'Segoe UI', sans-serif;
        color: #262626;
      ">
        <!-- IG header -->
        <div style="display:flex; align-items:center; gap:10px; padding:10px 12px;">
          <div style="
            width:32px; height:32px; border-radius:50%;
            background: linear-gradient(45deg, #f09433, #e6683c, #dc2743, #cc2366, #bc1888);
            padding: 2px; flex-shrink:0;
          ">
            <div style="width:100%; height:100%; border-radius:50%; background:#fff; display:flex; align-items:center; justify-content:center; overflow:hidden;"><img src="/images/teams/logos/lighthouse-1893.png" style="width:100%; height:100%; object-fit:contain;" onerror="this.outerHTML='⚽';"></div>
          </div>
          <div style="flex:1; min-width:0;">
            <div style="font-weight:600; font-size:13px; line-height:1.2;">lighthouse1893soccerclub</div>
            <div style="font-size:11px; color:#8e8e8e;">Sponsored</div>
          </div>
          <div style="font-size:18px; color:#262626;">···</div>
        </div>
        <!-- IG image -->
        ${imageBlock}
        <!-- IG CTA button -->
        <div style="padding:8px 12px;">
          <button style="width:100%; background:#1877F2; color:#fff; border:none; border-radius:6px; padding:9px; font-size:14px; font-weight:600; cursor:pointer;">${ctaLabel}</button>
        </div>
        <!-- IG action icons -->
        <div style="display:flex; align-items:center; padding:4px 12px 6px; gap:14px;">
          <span style="font-size:22px; cursor:pointer;">🤍</span>
          <span style="font-size:22px; cursor:pointer;">💬</span>
          <span style="font-size:22px; cursor:pointer;">↗</span>
          <span style="font-size:22px; margin-left:auto; cursor:pointer;">🔖</span>
        </div>
        <!-- IG caption -->
        <div style="padding:0 12px 12px; font-size:13px; line-height:1.5;">
          <span style="font-weight:600;">lighthouse1893soccerclub</span>
          ${bodyHtml ? ` ${bodyHtml}` : ''}
        </div>
      </div>`;

    return `
      <div style="max-width: 400px; margin: 0 auto; width: 100%;">
        <!-- Status badge -->
        <div style="display:flex; justify-content:space-between; align-items:center; margin-bottom: var(--space-3); gap: var(--space-2);">
          <div style="display:flex; align-items:center; gap:8px; min-width:0;">
            <span style="font-size:0.75rem; font-weight:600; color:${statusColor}; white-space:nowrap;">${statusLabel}</span>
            ${isNew ? '<span style="font-size:0.65rem; font-weight:700; color:#fff; background:#3b82f6; padding:1px 7px; border-radius:999px; letter-spacing:.03em;">NEW</span>' : ''}
            ${createdLabel ? `<span style="font-size:0.7rem; opacity:0.45; white-space:nowrap;">${createdLabel}</span>` : ''}
          </div>
          ${actions || ''}
        </div>
        <div style="font-weight:700; font-size:0.95rem; margin-bottom: var(--space-3);">${ad.name.replace(/&/g,'&amp;').replace(/</g,'&lt;')}</div>
        ${liveStats !== undefined ? this.renderLiveStats(liveStats) : ''}
        ${ad.draft ? this.renderDraftInfo(ad.raw) : ''}
        ${instagramMockup}
        <details style="margin-top: var(--space-3);">
          <summary style="cursor:pointer; font-size:0.8rem; opacity:0.7;">📘 Facebook view</summary>
          <div style="margin-top: var(--space-2);">${facebookMockup}</div>
        </details>
      </div>
    `;
  }
}
