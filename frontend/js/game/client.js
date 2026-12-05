// frontend/js/game/client.js
//
// The match page: connect → HELLO builds the scene → watch. A pure sim of the 2015/16
// Premier League (James 11/24: "it should be minimal options in the game its a sim right
// and should just play") — nobody edits a lineup or coaches from here. It just plays; the
// one opt-in is 🎮 TAKE OVER (12/03): drive one man yourself, Esc gives him back (input.js).
// What is left are ways to WATCH: camera, 2D / 3D, the brain overlay, speed, replay, and
// which two sides play. The teaching room is its own page (teach.html).
// All state shown is server snapshots; this file owns no game logic.

(function () {
  'use strict';

  const statusEl = document.getElementById('status');
  const boardEl = document.getElementById('scoreboard');
  const canvas = document.getElementById('game-canvas');
  // Two views of the one match (boot.js picks; James 11/16): the top-down 2D canvas or the 3D scene.
  const VIEW_2D = window.GAME_VIEW === '2d';
  const renderer = VIEW_2D ? new GameRenderer2D(canvas) : new GameRenderer(canvas);
  let viewMenu = null;    // ☰ View (view-menu.js), set once the controls exist
  let hello = null;
  let toastTimer = null;
  let discipline = [];    // Law 12.4 (2.15): each slot's record this match, from DISCIPLINE

  // Names for EVENT frames (PROTOCOL.md §7 / MatchEventType).
  const EVENT_NAMES = { 1: 'GOAL!', 2: 'Throw-in', 3: 'Goal kick',
                        4: 'Corner', 5: 'Kickoff', 6: 'Half time',
                        7: 'FULL TIME', 10: 'Offside', 12: 'Foul', 13: 'Foul in the box', 14: 'Drop ball' };   // 11 = the foul itself (advantage too): no toast

  // The referee's whistle (G5.2), synthesised: a pip for a restart, a longer
  // blast for a goal or the end of a half. Browsers only open audio after a
  // tap or a key, so the first events of a page may be silent.
  let audio = null;
  function openAudio() {
    try {
      if (!audio) audio = new (window.AudioContext || window.webkitAudioContext)();
      if (audio.state === 'suspended') audio.resume();
    } catch (e) { audio = null; }
  }
  window.addEventListener('pointerdown', openAudio);
  window.addEventListener('keydown', openAudio);
  function whistle(seconds) {
    if (!audio || audio.state !== 'running') return;
    const t = audio.currentTime;
    const gain = audio.createGain();
    gain.gain.setValueAtTime(0, t);
    gain.gain.linearRampToValueAtTime(0.05, t + 0.01);
    gain.gain.setValueAtTime(0.05, t + seconds - 0.03);
    gain.gain.linearRampToValueAtTime(0, t + seconds);
    gain.connect(audio.destination);
    [2650, 2790].forEach((hz) => {
      const o = audio.createOscillator();
      o.type = 'triangle';
      o.frequency.value = hz;
      o.connect(gain);
      o.start(t);
      o.stop(t + seconds);
    });
  }

  function toast(text, ms) {
    statusEl.textContent = text;
    if (toastTimer) clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { statusEl.textContent = hello ? `match ${hello.matchId}` : ''; }, ms || 2500);
  }

  let roster = [];        // [{name, number}] per slot, server-authoritative

  let teams = null;            // { home, away } from the TEAMS frame
  let isAdmin = false;         // HELLO capability bit 3
  let idTeams = null;          // [home, away] roster payloads: slot numbers
  // Each on-pitch figure: its formation slot's shirt number + last name.
  function applyIdentities() {
    const figs = renderer.figures || [];
    if (!figs.length || !roster.length) return;
    const perTeam = figs.length / 2;
    figs.forEach((f, i) => {
      const side = i < perTeam ? 0 : 1;
      const k = side ? i - perTeam : i;
      // 1.17: the engine's own position number first (no sign-in needed),
      // then the club API's, then slot order.
      const nums = idTeams && idTeams[side] && idTeams[side].numbers;
      const n = (roster[i] && roster[i].number) || (nums && nums[k]) || (k + 1);
      f.setIdentity(n, roster[i] && roster[i].name);
    });
  }
  const teamCache = {};        // team name → /api/game/roster payload
  const authHeaders = () => {
    let t = '';
    try { t = localStorage.getItem('token') || ''; } catch (e) { /* none */ }
    return Object.assign({ 'Content-Type': 'application/json' }, t ? { Authorization: 'Bearer ' + t } : {});
  };
  const esc = (t) => String(t).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  // Mig 5088: what each side's PLAN says for every starter (plan · position class · variant · role · his man ·
  // the team's lines) — what the engine plays from, against the other side's formation. /api/game/plan = game_team_plan.
  let plans = [[], []];
  async function loadPlans(home, away, h, a) {
    const one = async (team, against) => {
      try {
        const r = await fetch('/api/game/plan?team=' + encodeURIComponent(team) + '&against=' + encodeURIComponent(against || ''), { headers: authHeaders() });
        return r.ok ? await r.json() : [];
      } catch (e) { return []; }
    };
    plans = await Promise.all([one(home, a && a.formation), one(away, h && h.formation)]);
    paintStates(true);
  }
  // His plan ON the pitch (owner 11/28): his team's line of engagement and defensive line across it, and a dashed
  // link to the man/men his plan names (their shirt numbers → their slots). Lines are metres from the goal his team
  // attacks (GameWire.attackSign: the ends change at half-time).
  function paintPlanOverlay() {
    if (!renderer.setPlan) return;
    if (!statesShown || statesSlot === null) { renderer.setPlan(null); return; }
    const half = Math.floor(((hello && hello.slotCount) || roster.length || 22) / 2);
    const team = statesSlot < half ? 0 : 1, rows = plans[team] || [];
    const me = rows.find((x) => x.ord === (team ? statesSlot - half : statesSlot)) || rows[0];
    if (!me) { renderer.setPlan(null); return; }
    const hx = (hello && hello.pitchHalfX) || 52.5;
    const at = (d) => (GameWire.attackSign(team, matchPeriod) > 0 ? hx - d : -hx + d);
    const fill = (s, o) => s.replace(/\{(\w+)\}/g, (_, k) => o[k] ?? '');
    const lines = [];
    if (me.engage_m > 0) lines.push({ x: at(me.engage_m), color: '#ffcc00', label: fill(stSay('hud_line_engage'), { m: Math.round(me.engage_m) }) });
    if (me.line_m > 0) lines.push({ x: at(me.line_m), color: '#4dd0e1', label: fill(stSay('hud_line_back'), { m: Math.round(hx * 2 - me.line_m) }) });
    // his named man is a DEFENDING job (owner 11/28: "why is firmino tied to drinkwater?"): drawn only while his own read
    // is that they have the ball — settled, just lost it, or their set piece
    const phases = (stTerms || []).filter((x) => x.kind === 'phase'), pr = stPoss && stPoss[statesSlot];
    const phase = pr && phases[pr.phase] ? phases[pr.phase].code : '';
    const defending = /^(defending_block|defensive_transition|their_set_piece)$/.test(phase);
    const them = teamSlots(1 - team), to = them.filter((i) => roster[i] && (me.men || []).includes(roster[i].number));
    renderer.setPlan({ lines, from: statesSlot, to: defending && me.ord === (team ? statesSlot - half : statesSlot) ? to : [],
      shadow: defending, them: teamSlots(1 - team), hiddenWord: stSay('hud_shadow_hidden'), openWord: stSay('hud_shadow_open') });
  }
  function planHtml(slot) {
    const half = Math.floor(((hello && hello.slotCount) || roster.length || 22) / 2);
    const team = slot < half ? 0 : 1, p = (plans[team] || []).find((x) => x.ord === (team ? slot - half : slot));
    if (!p) return '';
    const fill = (s, o) => s.replace(/\{(\w+)\}/g, (_, k) => o[k] ?? '');
    const top = fill(stSay('hud_plan'), { plan: p.plan, slot: p.slot });
    const bits = fill(stSay('hud_plan_detail'), { role: p.role || '—', man: p.man || '—', engage: Math.round(p.engage_m), line: Math.round(p.line_m) });
    // mig 5093: his ratings (70 = the 2015/16 league-average player; unlisted = 70)
    const rt = Object.entries(p.ratings || {}).sort((x, y) => y[1] - x[1]).map(([k, v]) => `${k.replace(/_/g, ' ')} ${v}`).join(' · ');
    return `<div style="font-size:11px;margin:2px 0 6px;line-height:1.35;"><b>${esc(top)}</b><br><span style="opacity:.8">${esc(bits)}</span>`
      + (rt ? `<br><span style="opacity:.7">${esc(rt)}</span>` : '') + `</div>`;
  }
  async function loadTeam(name, fresh) {
    if (!fresh && teamCache[name]) return teamCache[name];
    const r = await fetch('/api/game/roster?team=' + encodeURIComponent(name), { headers: authHeaders() });
    const j = await r.json().catch(() => ({}));
    if (!r.ok) throw new Error(j.error || 'HTTP ' + r.status);
    teamCache[name] = j;
    return j;
  }
  // Typing in the panel must not steer the player or fire game keys.
  const shieldKeys = (root) => root.querySelectorAll('input, textarea, select').forEach((el) => {
    for (const ev of ['keydown', 'keyup', 'keypress']) el.addEventListener(ev, (e) => e.stopPropagation());
  });

  let reconnectTimer = null;
  function scheduleReconnect() {
    if (reconnectTimer) return;
    reconnectTimer = setTimeout(() => {
      reconnectTimer = null;
      statusEl.textContent = 'reconnecting…';
      net.connect();
    }, 1500);
  }


  // ── Brain overlay (G4.41) — James: "we should have overlay that shows info
  // about players brain. pills to show just one guy etc or whole team. like
  // a hud … buckland does basically this in his book". Pills: off / one
  // player / home / away / both. Each shown player: what he decided, a line
  // to where he's going, a dashed line to the man he's acting on. ──
  // G4.57 HUD — James: "needs to be see through and off to side. maybe ukies
  // on one side and lh on other. we should be able to toggle players on and
  // off." One see-through panel per team (home left, away right): a row per
  // player — tick to draw his lines on the pitch, tap his name for his
  // decision. Ticks are remembered on this
  // device.
  let brainOn = false, brainLegend = [], brainEntries = null, brainOpen = null;
  let conceptLegend = {};   // 2.2: game_concepts id → { name, title } (the trainer's labels, mig 1199)
  // 🧠 States (owner 11/28: "show all states on game screen so that they are not changing spots on screen …
  // but can be all toggled off"): the tapped player's every machine in fixed rows, asleep dimmed. Names are
  // game_engine_terms (via /api/tactic-plans/taxonomy), words are message_templates kind 'taxonomy'.
  let statesShown = localStorage.getItem('fh.game.states') !== 'off';
  let stTerms = null, stCopy = new Map(), stJobs = null, stMachines = null, stPoss = null, stNames = null, stTx = {};
  // ONE source of names (owner 11/28: "align the names"): the 🔀 State machines tab (game_machines /
  // _states, their engine_code = the engine term's code). An engine machine or state shows that tab's title,
  // and the machine's description as its meaning; the engine's own term title only where the tab has none.
  function machineNames(tx) {
    const M = tx.machines || [], S = tx.machine_states || [];
    const mById = new Map(M.map((m) => [m.id, m]));
    const machine = new Map(), state = new Map(), job = new Map();
    for (const m of M) if (m.engine && (!machine.has(m.engine) || m.parent_state_id == null)) machine.set(m.engine, m);
    for (const s of S) {
      if (s.engine && !state.has(s.engine)) state.set(s.engine, s);
      const pm = mById.get(s.machine_id);
      if (pm && pm.code === 'player-job') job.set(s.code, s);
    }
    return {
      m: (t) => (t && machine.get(t.code)) ? machine.get(t.code).title : t ? t.title : '',
      mDef: (t) => (t && machine.get(t.code) && machine.get(t.code).note) || (t ? t.definition || '' : ''),
      s: (t) => (t && state.get(t.code)) ? state.get(t.code).title : t ? t.title : '',
      job: (t) => (t && job.get(t.code)) ? job.get(t.code).title : t ? t.title : '',
    };
  }

  const stSay = (tier) => stCopy.get(tier) || '';
  async function loadStateTerms() {
    if (stTerms) return;
    stTerms = [];
    try {
      const [r1, r2] = await Promise.all([fetch('/api/messages/templates/copy', { headers: authHeaders() }),
                                          fetch('/api/tactic-plans/taxonomy', { headers: authHeaders() })]);
      for (const t of (((await r1.json()).data || {}).templates || [])) if (t.kind === 'taxonomy' && !stCopy.has(t.tier)) stCopy.set(t.tier, t.body || '');
      const tx = r2.ok ? await r2.json() : {};
      stTerms = tx.engine || [];
      stNames = machineNames(tx);
      stTx = tx;
    } catch (_) { stTerms = []; }
    paintBrainSides();
    paintStates(true);
  }
  // ── HUD sections (docs/machine-sync-plan.md §5, owner 11/28: "have the machines on the hud like described"):
  // every engine machine goes in the section of its page machine's moment (a sub-machine takes its parent's);
  // no moment = what he reads, the action machines = what he is doing. Rows never move.
  const SECTION_OF_MOMENT = { out_of_possession: 'oop', in_possession: 'ip', to_defend: 'def', to_attack: 'att', set_piece: 'set' };
  const ACTION_MACHINES = new Set(['role', 'off_ball', 'ball_action']);
  // the Role state a machine hangs under (its page parent chain): 'role.second_defender' …, '' = the whole team's
  function roleLayerOf(code) {
    const M = stTx.machines || [], S = stTx.machine_states || [];
    const byId = new Map(M.map((m) => [m.id, m])), sById = new Map(S.map((x) => [x.id, x]));
    let m = M.find((x) => x.engine === code && x.parent_state_id == null) || M.find((x) => x.engine === code);
    for (let n = 0; m && m.parent_state_id != null && n < 8; n++) {
      const ps = sById.get(m.parent_state_id); if (!ps) break;
      if (ps.engine && ps.engine.startsWith('role.')) return ps.engine;
      m = byId.get(ps.machine_id);
    }
    return '';
  }
  function sectionOf(code) {
    const M = stTx.machines || [], S = stTx.machine_states || [];
    const byId = new Map(M.map((m) => [m.id, m])), sById = new Map(S.map((x) => [x.id, x]));
    let m = M.find((x) => x.engine === code && x.parent_state_id == null) || M.find((x) => x.engine === code);
    for (let n = 0; m && !m.moment && m.parent_state_id != null && n < 8; n++) { const ps = sById.get(m.parent_state_id); m = ps && byId.get(ps.machine_id); }
    if (ACTION_MACHINES.has(code)) return 'act';
    if (code.startsWith('sees_')) return 'sees';
    if (code === 'really') return 'gap';   // mig 5122: shown only in the gap card   // mig 5120: WHAT HE SEES — his perceived situation, its own box
    return (m && SECTION_OF_MOMENT[m.moment]) || 'reads';
  }
  // THE GAP (mig 5122; docs/game-brains.md §7): Really (football itself) · Plan says (his plan's piece for it) · He sees
  // (his perceived situation) · Doing (his Role) — and why they differ. Defending only.
  function stateOfMachine(i, code) {
    const m = (stTerms || []).find((x) => x.kind === 'machine' && x.code === code);
    if (!m) return null;
    const e = ((stMachines && stMachines[i]) || []).find((x) => x.machine === m.wire);
    if (!e) return null;
    const st = stTerms.find((x) => x.kind === 'machine_state' && x.parent === m.code && x.wire === e.state);
    return st ? { code: st.code.split('.').pop(), title: stNames.s(st), other: e.other } : null;
  }
  function gapHtml(i) {
    const really = stateOfMachine(i, 'really');
    if (!really) return '';
    const sees = stateOfMachine(i, 'sees_ball'), role = stateOfMachine(i, 'role');
    const P = (k) => stSay('hud_p_' + k) || k.toUpperCase();
    const doingOf = { first_defender: 'pressure', second_defender: 'cover', third_defender: 'balance', further_defender: 'balance', recovering: 'recovery' };
    const doing = role ? doingOf[role.code] || '' : '';
    // his plan: behind the line of engagement a presser holds; his named man/men in Balance = keep them in my shadow
    const half = Math.floor(((hello && hello.slotCount) || roster.length || 22) / 2);
    const team = i < half ? 0 : 1, me = (plans[team] || []).find((x) => x.ord === (team ? i - half : i));
    const hx = (hello && hello.pitchHalfX) || 52.5, ball = renderer.lastBall;
    const plan = really.code;
    let planText = P(really.code);
    if (really.code === 'pressure' && me && me.engage_m > 0 && ball) {
      const up = GameWire.attackSign(team, matchPeriod) > 0;
      const line = up ? hx - me.engage_m : -hx + me.engage_m;
      if (up ? ball.x < line : ball.x > line) planText = stSay('hud_plan_hold');   // contain (mig 5095), still pressure
    }
    if (really.code === 'balance' && me && me.man) planText = (stSay('hud_plan_men') || '{p} {men}').replace('{p}', P('balance')).replace('{men}', me.man);
    const rowG = (k, v, hi) => `<div style="display:flex;gap:6px;line-height:13px;margin:1px 0 3px;"><span style="flex:0 0 34%;opacity:.8;">${esc(k)}</span>`
      + `<span style="flex:1;min-width:0;overflow-wrap:anywhere;font-weight:${hi ? 800 : 600};">${esc(v)}</span></div>`;
    let h = rowG(stSay('hud_gap_really'), P(really.code), true)
      + rowG(stSay('hud_gap_plan'), planText, true)
      + rowG(stSay('hud_gap_sees'), sees ? sees.title : '—', false)
      + rowG(stSay('hud_gap_doing'), doing ? P(doing) : (role ? role.title : '—'), true);
    let verdict, ok = false;
    if (doing === plan) { verdict = stSay('hud_gap_ok'); ok = true; }
    else {
      const s = sees ? sees.code : '';
      const misread = (really.code === 'pressure' && s !== 'nearest') || (really.code === 'recovery' && s !== 'past')
        || ((really.code === 'cover' || really.code === 'balance') && (s === 'nearest' || s === 'past'));
      verdict = misread ? (stSay('hud_gap_misread') || '').replace('{sees}', sees ? sees.title : '—').replace('{really}', P(really.code))
                        : stSay('hud_gap_other');
    }
    h += `<div style="margin-top:3px;font-weight:800;color:${ok ? '#7cfc8a' : '#ffb020'};">${esc(verdict || '')}</div>`;
    return `<div style="margin:2px 0 6px;padding:4px 6px 5px;border-radius:8px;border:2px solid ${ok ? 'rgba(124,252,138,.7)' : 'rgba(255,176,32,.85)'};background:rgba(0,0,0,.25);">`
      + `<div style="font-weight:800;font-size:10px;letter-spacing:.06em;text-transform:uppercase;opacity:.75;margin:0 0 2px;">${esc(stSay('hud_gap') || '')}</div>${h}</div>`;
  }
  function statesSections(i) {
    const out = { reads: '', sees: '', gap: '', oop: '', ip: '', def: '', att: '', set: '', act: '' };
    if (!stTerms || !stTerms.length) return out;
    // whole names (owner 11/28: "i cant read the whole state … or show the whole name"): rows wrap, never cut with "…"
    const row = (k, v, on) => `<div style="display:flex;gap:6px;line-height:13px;margin:1px 0 3px;opacity:${on ? 1 : 0.35};">` +
      `<span style="flex:0 0 50%;min-width:0;white-space:normal;overflow-wrap:anywhere;">${esc(k)}</span>` +
      `<span style="flex:1;min-width:0;white-space:normal;overflow-wrap:anywhere;color:${on ? '#7cfc8a' : '#fff'};">${esc(v)}</span></div>`;
    const asleep = stSay('view_asleep') || '—';
    const phases = stTerms.filter((x) => x.kind === 'phase');
    const pr = stPoss && stPoss[i], ph = pr ? phases[pr.phase] : null;
    // 12/03 (mig 5346, his own copy of whose ball it is): the ball has turned and he has not noticed yet — said in words
    out.reads += row(stSay('box_possession') || '', ph ? ph.title + (pr.turning ? ' ' + (stSay('hud_poss_turning') || '…') : '') : asleep, !!ph);
    const code = stJobs && stJobs[i], st = code ? stTerms.find((x) => x.kind === 'state' && x.code === code) : null;
    out.act += row(stSay('tbl_job') || '', st ? stNames.job(st) : code || asleep, !!code);
    const be = brainEntries && brainEntries[i], dec = be ? stTerms.find((x) => x.kind === 'decision' && x.wire === be.why) : null;
    out.act += row(stSay('tbl_doing') || '', dec ? dec.title : asleep, !!dec);
    const awake = (stMachines && stMachines[i]) || [];
    // the formation's "which version?" machines fold into the Formation row (owner 11/28): one row, always there
    const isVersion = (c) => c.startsWith('formation_');
    const versionOf = () => {
      for (const x of awake) {
        const t = stTerms.find((q) => q.kind === 'machine' && q.wire === x.machine);
        if (!t || !isVersion(t.code)) continue;
        const vs = stTerms.find((q) => q.kind === 'machine_state' && q.parent === t.code && q.wire === x.state);
        if (vs) return stNames.s(vs);
      }
      return '';
    };
    // Out of possession in LAYERS (owner 11/28: "pressure cover balance … 1st 2nd and 3rd defenders"): each machine
    // under the Role state it hangs from on the State machines tab (its parent chain); none = the whole team's.
    const oopGroups = new Map();
    let myRole = '';
    for (const m of stTerms.filter((x) => x.kind === 'machine' && x.wire != null && !isVersion(x.code)).sort((a, b) => a.wire - b.wire)) {
      const e = awake.find((x) => x.machine === m.wire);
      const s = e ? stTerms.find((x) => x.kind === 'machine_state' && x.parent === m.code && x.wire === e.state) : null;
      let v = e ? (s ? stNames.s(s) : String(e.state)) + (e.other !== 255 ? ' → ' + slotName(e.other) : '') : asleep;
      if (m.code === 'formation' && e) { const ver = versionOf(); if (ver) v += ' — ' + ver; }
      if (m.code === 'role' && s) myRole = s.code;
      const sec = sectionOf(m.code);
      if (sec === 'oop') { const g = roleLayerOf(m.code); if (!oopGroups.has(g)) oopGroups.set(g, []); oopGroups.get(g).push(row(stNames.m(m), v, !!e)); }
      else out[sec] += row(stNames.m(m), v, !!e);
    }
    const S = stTx.machine_states || [];
    for (const g of ['', 'role.first_defender', 'role.second_defender', 'role.third_defender', 'role.further_defender', 'role.recovering']) {
      if (!oopGroups.has(g)) continue;
      // each layer its own card (owner 11/28: "sections separated and clear when he is in a section"): his layer
      // bright — green border, tinted, HE IS HERE; the others dimmed; the whole block's card neutral
      const st = S.find((x) => x.engine === g), on = g && g === myRole;
      const title = g ? (st ? st.title : g) : (stSay('hud_layer_team') || '');
      const dim = g && !on && myRole.indexOf('defender') >= 0;
      out.oop += `<div style="margin:6px 0;padding:4px 6px 5px;border-radius:8px;`
        + (on ? 'border:2px solid #7cfc8a;background:rgba(124,252,138,.14);box-shadow:0 0 10px rgba(124,252,138,.35);'
              : 'border:1px solid rgba(255,255,255,.22);background:rgba(255,255,255,.04);' + (dim ? 'opacity:.45;' : ''))
        + `"><div style="display:flex;align-items:center;gap:6px;margin-bottom:3px;font-size:10.5px;font-weight:800;letter-spacing:.02em;${on ? 'color:#7cfc8a;' : ''}">`
        + `<span style="flex:1;min-width:0;">${esc(title)}${on || !g ? '' : ` <span style="opacity:.6;font-weight:600;">· ${oopGroups.get(g).length}</span>`}</span>`
        + (on ? `<span style="flex:none;background:#7cfc8a;color:#0b1c3d;border-radius:6px;padding:0 6px;font-size:9.5px;">${esc(stSay('hud_layer_here') || 'HE IS HERE')}</span>` : '')
        + `</div>${on || !g ? oopGroups.get(g).join('') : ''}</div>`;   // only his layer (and the block) open: no scroll
    }
    return out;
  }
  let watchPicking = false;
  const brainPick = new Set();
  const BRAIN_KEY = 'fh-game-brain-picks';
  try { (JSON.parse(localStorage.getItem(BRAIN_KEY) || '[]') || []).forEach((i) => brainPick.add(i)); } catch (_) {}
  const savePicks = () => { try { localStorage.setItem(BRAIN_KEY, JSON.stringify([...brainPick])); } catch (_) {} };
  const brainBar = document.createElement('button');
  brainBar.type = 'button';
  brainBar.className = 'game-only';
  brainBar.dataset.hud = 'brain';
  brainBar.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);' +
    'top:calc(env(safe-area-inset-top, 0px) + 30px);z-index:20;border:0;border-radius:14px;' +
    'padding:5px 14px;font:700 11px system-ui,sans-serif;cursor:pointer;';
  brainBar.onclick = () => setBrainOn(!brainOn);
  const brainSides = [0, 1].map((team) => {
    const el = document.createElement('div');
    el.className = 'game-only';
    el.dataset.hud = 'brain';
    el.hidden = true;
    el.setAttribute('role', 'region');
    el.style.cssText = `position:fixed;${team === 0 ? 'left' : 'right'}:max(8px, env(safe-area-inset-${team === 0 ? 'left' : 'right'}, 0px));` +
      'bottom:max(10px, env(safe-area-inset-bottom, 0px));width:min(210px, 26vw);max-height:38vh;' +   // bottom corners: the 🧠 HUD owns the sides (11/28)
      'overflow:auto;background:rgba(8,12,18,.32);backdrop-filter:blur(3px);-webkit-backdrop-filter:blur(3px);' +
      'color:#fff;text-shadow:0 1px 2px rgba(0,0,0,.9);font:11px/1.35 system-ui,sans-serif;' +
      'border-radius:10px;z-index:20;padding:6px;';
    document.body.appendChild(el);
    return { el, collapsed: window.innerWidth < 700, rows: [] };
  });
  document.body.appendChild(brainBar);
  function teamSlots(team) {
    const n = (hello && hello.slotCount) || roster.length || 22;
    const half = Math.floor(n / 2);
    const out = [];
    for (let i = team === 0 ? 0 : half; i < (team === 0 ? half : n); i++) out.push(i);
    return out;
  }
  function slotName(i) {
    const r = roster[i];
    return r && r.name ? r.name : '#' + (i + 1);
  }
  function paintBrainBar() {
    brainBar.textContent = brainOn ? 'Brain on' : 'Brain off';
    brainBar.setAttribute('aria-pressed', String(brainOn));
    brainBar.style.background = brainOn ? '#ffcc00' : 'rgba(10,14,20,.55)';
    brainBar.style.color = brainOn ? '#0b1c3d' : '#fff';
  }
  function paintBrainSides() {   // structure: on roster / teams / toggles
    const names = [(teams && teams.home) || 'Home', (teams && teams.away) || 'Away'];
    brainSides.forEach((side, team) => {
      side.el.hidden = !brainOn;
      side.el.setAttribute('aria-label', names[team] + ' brains');
      const slots = teamSlots(team);
      const all = slots.every((i) => brainPick.has(i));
      let h = `<div style="display:flex;align-items:center;gap:4px;margin-bottom:4px;">` +
        `<strong style="flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(names[team])}</strong>` +
        `<button type="button" data-all="${team}" style="${pill()}">${all ? 'None' : 'All'}</button>` +
        `<button type="button" data-fold="${team}" aria-expanded="${!side.collapsed}" aria-label="${side.collapsed ? 'Show' : 'Hide'} players" style="${pill()}">${side.collapsed ? '▸' : '▾'}</button></div>`;
      if (!side.collapsed) for (const i of slots) {
        h += `<div data-row="${i}" style="padding:2px 0;border-top:1px solid rgba(255,255,255,.12);">` +
          `<div style="display:flex;align-items:center;gap:5px;">` +
          `<input type="checkbox" id="bp-${i}" data-pick="${i}" ${brainPick.has(i) ? 'checked' : ''} aria-label="Show ${esc(slotName(i))} on the pitch" style="margin:0;width:14px;height:14px;min-width:0;min-height:0;">` +
          `<button type="button" data-open="${i}" style="all:unset;cursor:pointer;flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(slotName(i))}</button></div>` +
          `<div data-why="${i}" style="padding-left:19px;color:#ffcc00;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;"></div>` +
          `<div data-det="${i}" style="padding-left:19px;opacity:.85;"${brainOpen === i ? '' : ' hidden'}></div></div>`;
      }
      side.el.innerHTML = h;
    });
    updateBrainRows();
  }
  function pill() {
    return 'border:0;border-radius:8px;padding:1px 7px;font:700 10px system-ui,sans-serif;cursor:pointer;' +
      'background:rgba(255,255,255,.18);color:#fff;min-width:0;min-height:0;';
  }
  function updateBrainRows() {   // text only, every BRAIN frame (~5 Hz)
    if (!brainOn) return;
    for (const side of brainSides) {
      for (const el of side.el.querySelectorAll('[data-why]')) {
        const i = Number(el.dataset.why);
        const e = brainEntries && brainEntries[i];
        // Out of possession: the concept he's playing, in the board's words (trainer step 1).
        const c = e && e.concept !== 255 ? conceptLegend[e.concept] : null;
        const why = c ? c.title : e ? brainLegend[e.why] || '?' : '…';
        const other = e && e.other !== 255 ? ' → ' + slotName(e.other) : '';
        el.textContent = why + other;
        el.style.color = c ? '#7fd7ff' : '#ffcc00';
      }
      for (const el of side.el.querySelectorAll('[data-det]')) {
        if (el.hidden) continue;
        const i = Number(el.dataset.det);
        const e = brainEntries && brainEntries[i];
        const why = e ? brainLegend[e.why] || '' : '';
        const c = e && e.concept !== 255 ? conceptLegend[e.concept] : null;
        el.textContent = c ? `${why} · concept ${e.concept} ${c.name}` : why;
      }
    }
    renderer.setBrain({ entries: brainEntries, legend: brainLegend, concepts: conceptLegend, show: brainPick });
  }
  for (const side of brainSides) {
    side.el.addEventListener('click', (ev) => {
      const t = ev.target;
      if (t.dataset.all !== undefined) {
        const slots = teamSlots(Number(t.dataset.all));
        const all = slots.every((i) => brainPick.has(i));
        for (const i of slots) all ? brainPick.delete(i) : brainPick.add(i);
        savePicks(); paintBrainSides();
      } else if (t.dataset.fold !== undefined) {
        side.collapsed = !side.collapsed; paintBrainSides();
      } else if (t.dataset.open !== undefined) {
        const i = Number(t.dataset.open);
        brainOpen = brainOpen === i ? null : i; paintBrainSides();
      }
    });
    side.el.addEventListener('change', (ev) => {
      const t = ev.target;
      if (t.dataset.pick === undefined) return;
      const i = Number(t.dataset.pick);
      t.checked ? brainPick.add(i) : brainPick.delete(i);
      savePicks(); paintBrainSides();
    });
  }
  function setBrainOn(on) {
    if (on === brainOn) return;
    brainOn = on;
    // First time on with nothing ticked: show everyone.
    if (on && brainPick.size === 0) for (const t of [0, 1]) for (const i of teamSlots(t)) brainPick.add(i);
    net.brainWatch(on || statesShown);
    paintBrainBar();
    paintBrainSides();
    if (!on) renderer.setBrain(null);
  }

  // ── 🧠 STATES panel (owner 11/28: "it should pick a player right now by default and states should show …
  // it should stay with that player unless i change … menu should allow drop down to pick"). Bottom left,
  // on by default: a player list (remembered on this device; the menu's Watch list picks him too), then his
  // every machine in fixed rows. 🧠 folds it to the header (remembered). ──
  let matchPeriod = 1;   // the snapshot's period (Law 8.1: which end each side attacks, GameWire.attackSign)
  let statesSlot = null;   // every launch follows the home side's 9 (owner 11/28); a pick holds for the visit
  const statesPanel = document.createElement('div');
  statesPanel.className = 'game-only';
  statesPanel.dataset.hud = 'follow';   // lives in ☰ Menu: nothing top-centre or bottom-centre over the pitch (owner 11/28)
  const HUD_BOX = 'position:fixed;overflow:auto;background:rgba(8,12,18,.55);backdrop-filter:blur(3px);-webkit-backdrop-filter:blur(3px);' +
    'color:#fff;text-shadow:0 1px 2px rgba(0,0,0,.9);font:11px/1.35 system-ui,sans-serif;border-radius:10px;z-index:21;padding:6px;';
  statesPanel.style.cssText = HUD_BOX + 'left:50%;transform:translateX(-50%);top:calc(env(safe-area-inset-top, 0px) + 44px);width:min(380px, 60vw);';
  const hudBox = (css) => { const el = document.createElement('div'); el.className = 'game-only'; el.style.cssText = HUD_BOX + css; document.body.appendChild(el); return el; };
  // Four corners, the middle clear (owner 11/28: "clear middle … own goal top left transition to defense then right
  // under def. top right trans to off then right under offense. then bottom right and bot left whatever"): the top
  // corner on the side of the goal HIS team defends = we lose it → out of possession; the other top corner = we win
  // it → in possession; the bottom corners = his reads + plan, his actions + set pieces. Team 0 defends −x (screen left).
  // no scroll bars (owner 11/28: "get rid of scroll"): the boxes size to what they show; the layer cards fold
  const TOP = 'top:calc(env(safe-area-inset-top, 0px) + 44px);width:min(270px, 26vw);overflow:hidden !important;';
  const BOT = 'bottom:max(10px, env(safe-area-inset-bottom, 0px));width:min(270px, 26vw);overflow:hidden !important;';
  const hudTL = hudBox('left:max(8px, env(safe-area-inset-left, 0px));' + TOP);
  const hudTR = hudBox('right:max(8px, env(safe-area-inset-right, 0px));' + TOP);
  const hudBL = hudBox('left:max(8px, env(safe-area-inset-left, 0px));' + BOT);
  const hudBR = hudBox('right:max(8px, env(safe-area-inset-right, 0px));' + BOT);
  statesPanel.innerHTML = `<div style="display:flex;gap:4px;align-items:center;">` +
    `<select data-st-pick aria-label="Player" style="flex:1;min-width:0;height:26px;border-radius:8px;border:0;padding:0 4px;font:700 11px system-ui,sans-serif;background:#1b2433;color:#fff;color-scheme:dark;"></select>` +
    `<button type="button" data-st-fold style="${pill()}font-size:13px;padding:2px 8px;">🧠</button></div><div data-st-body style="margin-top:4px;"></div>`;
  shieldKeys(statesPanel);
  document.body.appendChild(statesPanel);
  const stPick = statesPanel.querySelector('[data-st-pick]'), stBody = statesPanel.querySelector('[data-st-body]');
  const stFold = statesPanel.querySelector('[data-st-fold]');
  function defaultStatesSlot() {   // the home side's 9 (owner 11/28: "9 on 1 is selected by default"), else its striker, else a central midfielder
    const slots = teamSlots(0);
    const nine = slots.find((i) => roster[i] && roster[i].number === 9) ?? slots.find((i) => roster[i] && /^(ST|CF)$/.test(roster[i].label || ''));
    if (nine != null) return nine;
    const mid = slots.find((i) => roster[i] && /^(DM|CM|LCM|RCM|CDM)$/.test(roster[i].label || ''));
    return mid != null ? mid : slots.find((i) => !(roster[i] && /^GK$/.test(roster[i].label || ''))) ?? slots[1] ?? 0;
  }
  function setStatesSlot(i) {
    statesSlot = i;
    stPick.value = String(i);
    if (renderer.setMonitorSlot) renderer.setMonitorSlot(statesShown ? i : null);
    paintStates();
  }
  function paintStatesList() {
    const names = [(teams && teams.home) || 'Home', (teams && teams.away) || 'Away'];
    let h = '';
    [0, 1].forEach((team) => {
      h += `<optgroup label="${esc(names[team])}">`;
      for (const i of teamSlots(team)) {
        const n = roster[i] && roster[i].number;
        h += `<option value="${i}">${esc((n ? '#' + n + ' ' : '') + slotName(i) + (roster[i] && roster[i].label ? ' (' + roster[i].label + ')' : ''))}</option>`;
      }
      h += '</optgroup>';
    });
    stPick.innerHTML = h;
    const n = (hello && hello.slotCount) || roster.length || 0;
    if (statesSlot === null || statesSlot >= n) { if (roster.length) setStatesSlot(defaultStatesSlot()); }
    else { stPick.value = String(statesSlot); if (renderer.setMonitorSlot) renderer.setMonitorSlot(statesShown ? statesSlot : null); }
  }
  let stPaintAt = 0;
  function paintStates(force) {
    stFold.style.background = statesShown ? '#ffcc00' : 'rgba(255,255,255,.18)';
    stFold.style.color = statesShown ? '#0b1c3d' : '#fff';
    stFold.title = stSay('view_states_toggle_title');
    stBody.hidden = !statesShown;
    for (const el of [hudTL, hudTR, hudBL, hudBR]) el.hidden = !statesShown;
    if (!statesShown || statesSlot === null) { if (renderer.setPlan) renderer.setPlan(null); return; }
    const now = performance.now();
    if (!force && now - stPaintAt < 200) return;   // 5 a second is plenty to read
    stPaintAt = now;
    const sec = statesSections(statesSlot);
    const momentTitle = (code) => ((stTx.moments || []).find((m) => m.code === code) || {}).title || code;
    const head = (t) => `<div style="font-weight:800;font-size:10px;letter-spacing:.06em;text-transform:uppercase;opacity:.75;margin:4px 0 2px;">${esc(t)}</div>`;
    stBody.innerHTML = '';   // the middle stays clear: only the picker
    paintPlanOverlay();
    const half = Math.floor(((hello && hello.slotCount) || roster.length || 22) / 2);
    const ownLeft = GameWire.attackSign(statesSlot < half ? 0 : 1, matchPeriod) > 0;   // his team's goal on the left (−x) as the broadcast sees it (ends change at half-time)
    // mig 5120: WHAT HE SEES first — the situation he perceives — then what he does about it
    const sees = sec.sees ? `<div style="margin:2px 0 6px;padding:4px 6px 5px;border-radius:8px;border:1px solid rgba(255,214,0,.55);background:rgba(255,214,0,.07);">`
      + head(stSay('hud_sees')) + sec.sees + `</div>` : '';
    const defend = gapHtml(statesSlot) + sees + head(momentTitle('to_defend')) + sec.def + head(momentTitle('out_of_possession')) + sec.oop;
    const attack = head(momentTitle('to_attack')) + sec.att + head(momentTitle('in_possession')) + sec.ip;
    (ownLeft ? hudTL : hudTR).innerHTML = defend;
    (ownLeft ? hudTR : hudTL).innerHTML = attack;
    hudBL.innerHTML = planHtml(statesSlot) + head(stSay('hud_reads')) + sec.reads;
    hudBR.innerHTML = head(stSay('hud_actions')) + sec.act + head(momentTitle('set_piece')) + sec.set;
  }
  stPick.addEventListener('change', () => { setStatesSlot(Number(stPick.value)); stPick.blur(); });
  stFold.addEventListener('click', () => {
    statesShown = !statesShown;
    localStorage.setItem('fh.game.states', statesShown ? 'on' : 'off');
    net.brainWatch(brainOn || statesShown);
    if (renderer.setMonitorSlot) renderer.setMonitorSlot(statesShown ? statesSlot : null);
    paintStates(true);
  });
  if (statesShown) loadStateTerms();
  paintBrainBar();

  // ── Matchup (G5.35, admin) — James: "i should be able to select any
  // matchup from a drop down". Any two of the teams (the 2015/16 Premier
  // League sides), kicked off fresh; everyone watching sees the new match. ──
  let teamList = [];
  const matchBar = document.createElement('div');
  matchBar.className = 'game-only';
  matchBar.dataset.hud = 'match';
  matchBar.hidden = true;
  matchBar.setAttribute('role', 'group');
  matchBar.setAttribute('aria-label', 'Matchup');
  matchBar.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);' +
    'top:calc(env(safe-area-inset-top, 0px) + 124px);display:flex;flex-wrap:wrap;justify-content:center;gap:6px;' +
    'align-items:center;z-index:20;max-width:calc(100vw - 32px);background:rgba(10,14,20,.55);' +
    'padding:3px 6px;border-radius:14px;font:700 11px system-ui,sans-serif;color:#fff;';
  const mbSel = 'border:0;border-radius:10px;padding:3px 6px;font:700 11px system-ui,sans-serif;' +
    'background:rgba(255,255,255,.15);color:#fff;max-width:42vw;';
  matchBar.innerHTML =
    `<select data-mb="home" aria-label="Home team" style="${mbSel}"></select>` +
    `<span>v</span>` +
    `<select data-mb="away" aria-label="Away team" style="${mbSel}"></select>` +
    `<button type="button" data-mb="go" title="Kick off this match" ` +
    `style="border:0;border-radius:10px;padding:3px 9px;font:700 11px system-ui,sans-serif;cursor:pointer;` +
    `background:#ffcc00;color:#0b1c3d;">⚽ Kick off</button>`;
  document.body.appendChild(matchBar);
  const mbHome = matchBar.querySelector('[data-mb="home"]');
  const mbAway = matchBar.querySelector('[data-mb="away"]');
  const mbGo = matchBar.querySelector('[data-mb="go"]');
  function paintMatchBar() {
    matchBar.hidden = !isAdmin || teamList.length < 2;
    for (const [sel, cur] of [[mbHome, teams && teams.home], [mbAway, teams && teams.away]]) {
      if (sel.options.length !== teamList.length) {
        sel.innerHTML = '';
        for (const n of teamList) {
          const o = document.createElement('option');
          o.value = n; o.textContent = n;
          sel.appendChild(o);
        }
      }
      if (cur && teamList.includes(cur)) sel.value = cur;
    }
    const same = mbHome.value === mbAway.value;
    mbGo.disabled = same;
    mbGo.style.opacity = same ? '.5' : '1';
  }
  mbHome.addEventListener('change', () => { mbGo.disabled = mbHome.value === mbAway.value; mbGo.style.opacity = mbGo.disabled ? '.5' : '1'; });
  mbAway.addEventListener('change', () => { mbGo.disabled = mbHome.value === mbAway.value; mbGo.style.opacity = mbGo.disabled ? '.5' : '1'; });
  mbGo.addEventListener('click', () => {
    if (mbHome.value === mbAway.value) return;
    net.newMatch(mbHome.value, mbAway.value);
    toast(`⚽ ${mbHome.value} v ${mbAway.value} — kick-off`, 2500);
  });

  // ── Sim speed (G4.61, admin) — James: "slow mo … or speed up but with
  // same physics … slow mo would allow me to really see the tactics and
  // movements and help coach it". The server ticks slower or faster; each
  // tick is the same tick. ⏸ pauses (the camera still moves: a freeze
  // frame). Everyone watching sees the speed the coach picks. ──
  const SPEEDS = [5, 10, 25, 50, 75, 100, 150, 200, 400];
  let simSpeed = 100, resumeSpeed = 100;
  const speedBar = document.createElement('div');
  speedBar.className = 'game-only';
  speedBar.dataset.hud = 'speed';
  speedBar.hidden = true;
  speedBar.setAttribute('role', 'group');
  speedBar.setAttribute('aria-label', 'Game speed');
  speedBar.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);' +
    'top:calc(env(safe-area-inset-top, 0px) + 92px);display:flex;gap:6px;align-items:center;z-index:20;' +
    'background:rgba(10,14,20,.55);padding:3px 8px 3px 4px;border-radius:14px;font:700 11px system-ui,sans-serif;color:#fff;';
  const spPill = 'border:0;border-radius:10px;padding:3px 9px;font:700 11px system-ui,sans-serif;cursor:pointer;min-height:0;min-width:0;';
  speedBar.innerHTML =
    `<button type="button" data-speed="pause" title="Pause / play" style="${spPill}background:#ffcc00;color:#0b1c3d;">⏸</button>` +
    `<button type="button" data-speed="down" title="Slower" aria-label="Slower" style="${spPill}background:rgba(255,255,255,.15);color:#fff;">−</button>` +
    `<input type="range" min="0" max="${SPEEDS.length - 1}" step="1" value="${SPEEDS.indexOf(100)}" ` +
    `aria-label="Speed" style="width:110px;min-height:0;accent-color:#ffcc00;">` +
    `<button type="button" data-speed="up" title="Faster" aria-label="Faster" style="${spPill}background:rgba(255,255,255,.15);color:#fff;">+</button>` +
    `<span data-speed-label style="min-width:44px;text-align:right;">1×</span>` +
    `<button type="button" data-speed="live" title="Back to live speed" style="${spPill}background:rgba(255,255,255,.15);color:#fff;">1×</button>`;
  document.body.appendChild(speedBar);
  const speedRange = speedBar.querySelector('input');
  const speedLabel = speedBar.querySelector('[data-speed-label]');
  const fmtSpeed = (p) => (p === 0 ? 'paused' : (p / 100) + '×');
  // ⏱ The time slider on screen (owner 11/28: "we need slider bar for time. so i can see in slow mo"): the same speeds
  // as the menu's bar (5 % … 400 %), pause, 1×.
  const timeBar = document.createElement('div');
  timeBar.className = 'game-only';
  timeBar.setAttribute('role', 'group');
  timeBar.setAttribute('aria-label', 'Slow motion');
  // thin, top centre (owner 11/28: "do thin one at top") — one slim row; the HUD's corner boxes stay where they are
  const thin = 'border:0;border-radius:8px;padding:0 7px;height:18px;line-height:18px;font:700 11px system-ui,sans-serif;cursor:pointer;min-height:0;min-width:0;';
  timeBar.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);top:calc(env(safe-area-inset-top, 0px) + 6px);z-index:22;' +
    'display:flex;align-items:center;gap:5px;padding:2px 6px;border-radius:12px;height:22px;box-sizing:border-box;' +
    'background:rgba(8,12,18,.55);color:#fff;font:700 11px system-ui,sans-serif;';
  timeBar.innerHTML =
    `<button type="button" data-speed="pause" title="Pause / play" style="${thin}background:#ffcc00;color:#0b1c3d;">⏸</button>` +
    `<button type="button" data-speed="down" title="Slower" aria-label="Slower" style="${thin}background:rgba(255,255,255,.15);color:#fff;">−</button>` +
    `<input type="range" min="0" max="${SPEEDS.length - 1}" step="1" value="${SPEEDS.indexOf(100)}" aria-label="Speed" ` +
    `style="width:min(220px, 22vw);height:14px;min-height:0;margin:0;accent-color:#ffcc00;cursor:pointer;">` +
    `<button type="button" data-speed="up" title="Faster" aria-label="Faster" style="${thin}background:rgba(255,255,255,.15);color:#fff;">+</button>` +
    `<span data-speed-label style="min-width:42px;text-align:center;">1×</span>` +
    `<button type="button" data-speed="live" title="Back to live speed" style="${thin}background:rgba(255,255,255,.15);color:#fff;">1×</button>`;
  document.body.appendChild(timeBar);
  shieldKeys(timeBar);
  const timeRange = timeBar.querySelector('input'), timeLabel = timeBar.querySelector('[data-speed-label]');
  timeRange.addEventListener('input', () => { const p = SPEEDS[Number(timeRange.value)]; timeLabel.textContent = fmtSpeed(p); net.setSpeed(p); });
  timeBar.addEventListener('click', (ev) => {
    const b = ev.target.closest('[data-speed]');
    if (!b) return;
    if (b.dataset.speed === 'live') net.setSpeed(100);
    else if (b.dataset.speed === 'down' || b.dataset.speed === 'up') {
      const k = Number(timeRange.value) + (b.dataset.speed === 'up' ? 1 : -1);
      if (k >= 0 && k < SPEEDS.length) net.setSpeed(SPEEDS[k]);
    } else if (simSpeed === 0) net.setSpeed(resumeSpeed || 100);
    else net.setSpeed(0);
  });
  function paintSpeedBar() {
    speedBar.hidden = !isAdmin;
    timeBar.hidden = !isAdmin;
    timeLabel.textContent = fmtSpeed(simSpeed);
    timeBar.querySelector('[data-speed="pause"]').textContent = simSpeed === 0 ? '▶' : '⏸';
    speedLabel.textContent = fmtSpeed(simSpeed);
    speedBar.querySelector('[data-speed="pause"]').textContent = simSpeed === 0 ? '▶' : '⏸';
    if (simSpeed > 0) {
      let k = 0;   // nearest stop
      SPEEDS.forEach((s, i) => { if (Math.abs(s - simSpeed) < Math.abs(SPEEDS[k] - simSpeed)) k = i; });
      speedRange.value = String(k);
      timeRange.value = String(k);
    }
  }
  speedRange.addEventListener('input', () => {
    const p = SPEEDS[Number(speedRange.value)];
    speedLabel.textContent = fmtSpeed(p);
    net.setSpeed(p);
  });
  speedBar.addEventListener('click', (ev) => {
    const b = ev.target.closest('[data-speed]');
    if (!b) return;
    if (b.dataset.speed === 'live') net.setSpeed(100);
    else if (b.dataset.speed === 'down' || b.dataset.speed === 'up') {
      // One stop along the slider (from the resume speed while paused).
      const k = Number(speedRange.value) + (b.dataset.speed === 'up' ? 1 : -1);
      if (k >= 0 && k < SPEEDS.length) net.setSpeed(SPEEDS[k]);
    } else if (simSpeed === 0) net.setSpeed(resumeSpeed || 100);
    else { resumeSpeed = simSpeed; net.setSpeed(0); }
  });

  // ── Replay (G4.62) — James: "not seeing replay or rewind more
  // importantly" / "slider bar needs buttons on the side to increment".
  // Viewer-side: the renderer keeps 2 minutes of snapshots; ⏪ Replay
  // rewinds 10 s, paused. Scrub the timeline, step a frame (‹ ›) or a
  // second (« »), play at ¼ / ½ / 1×, LIVE to return. The Brain HUD shows
  // what each player was thinking at that moment. The match runs on. ──
  const RATES = [0.1, 0.25, 0.5, 1];
  const brainHist = [];   // [{tick, entries}] — the BRAIN feed, by the tick it arrived at
  const replayBar = document.createElement('div');
  replayBar.className = 'game-only';
  replayBar.dataset.hud = 'replay';
  replayBar.setAttribute('role', 'group');
  replayBar.setAttribute('aria-label', 'Replay');
  replayBar.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);display:flex;flex-wrap:wrap;' +
    'justify-content:center;gap:4px;align-items:center;z-index:20;max-width:calc(100vw - 32px);' +
    'background:rgba(10,14,20,.55);padding:3px 6px;border-radius:14px;font:700 11px system-ui,sans-serif;color:#fff;';
  const rpBtn = (key, label, title, bg) =>
    `<button type="button" data-rp="${key}" title="${title}" aria-label="${title}" style="${spPill}` +
    `background:${bg || 'rgba(255,255,255,.15)'};color:${bg ? '#0b1c3d' : '#fff'};">${label}</button>`;
  document.body.appendChild(replayBar);
  function paintReplayBar() {
    replayBar.style.top = `calc(env(safe-area-inset-top, 0px) + ${isAdmin ? 156 : 60}px)`;
    const rp = renderer.replay;
    if (!rp) {
      replayBar.innerHTML = rpBtn('start', '⏪ Replay', 'Rewind 10 seconds', '#ffcc00');
      return;
    }
    replayBar.innerHTML =
      rpBtn('play', rp.playing ? '⏸' : '▶', 'Play / pause the replay', '#ffcc00') +
      rpBtn('back1s', '«', 'Back one second') + rpBtn('back1', '‹', 'Back one frame') +
      `<input type="range" data-rp="scrub" aria-label="Replay position" style="width:150px;min-height:0;accent-color:#ffcc00;">` +
      rpBtn('fwd1', '›', 'Forward one frame') + rpBtn('fwd1s', '»', 'Forward one second') +
      `<span data-rp-label style="min-width:52px;text-align:right;"></span>` +
      `<select data-rp="rate" aria-label="Replay speed" style="font:700 11px system-ui,sans-serif;border-radius:10px;border:0;padding:3px 4px;min-height:0;">` +
      RATES.map((r) => `<option value="${r}"${r === rp.rate ? ' selected' : ''}>${r}×</option>`).join('') + `</select>` +
      rpBtn('live', 'LIVE', 'Back to the live match', '#e33');
    syncReplayBar();
  }
  // The timeline and the "−12.3 s" label follow the replay every frame.
  function syncReplayBar() {
    const rp = renderer.replay, span = renderer.historySpan();
    if (!rp || !span) return;
    const scrub = replayBar.querySelector('[data-rp="scrub"]');
    if (scrub && document.activeElement !== scrub) {
      scrub.min = span.first; scrub.max = span.last; scrub.step = 1;
      scrub.value = Math.round(rp.tick);
    }
    const label = replayBar.querySelector('[data-rp-label]');
    if (label) label.textContent = '−' + ((span.last - rp.tick) / 30).toFixed(1) + ' s';
    const play = replayBar.querySelector('[data-rp="play"]');
    if (play && play.textContent !== (rp.playing ? '⏸' : '▶')) play.textContent = rp.playing ? '⏸' : '▶';
  }
  function stepReplay(ticks) {
    const rp = renderer.replay;
    if (!rp) return;
    rp.playing = false;
    rp.tick = Math.round(rp.tick) + ticks;
  }
  replayBar.addEventListener('click', (ev) => {
    const b = ev.target.closest('button[data-rp]');
    if (!b) return;
    const k = b.dataset.rp, rp = renderer.replay;
    if (k === 'start') renderer.startReplay(10 * 30);
    else if (k === 'live') { renderer.stopReplay(); brainEntries = brainHist.length ? brainHist[brainHist.length - 1].entries : null; updateBrainRows(); }
    else if (k === 'play' && rp) {
      const span = renderer.historySpan();
      if (!rp.playing && span && rp.tick >= span.last) rp.tick = span.first;   // at the end: from the top
      rp.playing = !rp.playing;
    }
    else if (k === 'back1') stepReplay(-1);
    else if (k === 'fwd1') stepReplay(1);
    else if (k === 'back1s') stepReplay(-30);
    else if (k === 'fwd1s') stepReplay(30);
    paintReplayBar();
  });
  replayBar.addEventListener('input', (ev) => {
    const el = ev.target;
    if (!renderer.replay) return;
    if (el.dataset.rp === 'scrub') { renderer.replay.playing = false; renderer.replay.tick = Number(el.value); syncReplayBar(); }
  });
  replayBar.addEventListener('change', (ev) => {
    if (ev.target.dataset.rp === 'rate' && renderer.replay) renderer.replay.rate = Number(ev.target.value);
  });
  paintReplayBar();
  // In replay the HUD reads the brain feed as it was at the replayed tick.
  let replayBrainAt = null;
  function syncReplayBrain() {
    const rp = renderer.replay;
    if (!rp || !brainOn || !brainHist.length) return;
    let e = null;
    for (let i = brainHist.length - 1; i >= 0; i--) if (brainHist[i].tick <= rp.tick) { e = brainHist[i]; break; }
    if (!e || e === replayBrainAt) return;
    replayBrainAt = e;
    brainEntries = e.entries;
    updateBrainRows();
  }

  // The concept loop that ran here (?concept=) is its own page now — concept.html,
  // js/teach/concept.js: this page is the match and nothing else.

  const net = new GameNet({
    onDiscipline(st, late) {   // Law 12.4 (2.15): 0 clean, 1 cautioned, 2 sent off — a card is shown as the picture gets there
      const lag = renderer.leadTicks() * 1000 / ((renderer.tickRate || 30) * (renderer.speed || 1));
      if (lag > 50 && !late) { setTimeout(() => this.onDiscipline(st, true), lag); return; }
      st.forEach((s, i) => {
        const was = discipline[i] || 0;
        if (s === 1 && was === 0) toast(say('ev_caution').replace('{name}', slotName(i)), 2500);
        else if (s === 2 && was !== 2) toast(say(was === 1 ? 'ev_second_caution' : 'ev_sending_off').replace('{name}', slotName(i)), 3500);
      });
      discipline = st.slice();
      if (renderer.setSentOff) renderer.setSentOff(new Set(st.map((s, i) => (s === 2 ? i : -1)).filter((i) => i >= 0)));
    },
    onInterval(left) {   // Law 7.2 (2.13): the half-time interval's seconds left, 0 = the second half is on
      intervalLeft = left;
      paintReady();
    },
    onSpeed(pct) {
      simSpeed = pct;
      if (pct > 0) resumeSpeed = pct;
      renderer.setSpeed(pct);
      paintSpeedBar();
    },
    onHello(h) {
      hello = h;
      if (!renderer.built) {        // reconnects reuse the scene
        renderer.buildWorld(h);
        renderer.built = true;
      }
      // Admin capability (bit 3) shows the level pickers; player (bit 0) may take a man over.
      isAdmin = !!(h.capabilities & 8);
      canPlay = !!(h.capabilities & 1);
      paintTake();
      paintSpeedBar();
      paintMatchBar();
      paintReplayBar();
      statusEl.textContent = `match ${h.matchId}`;
      if (statesShown || brainOn) net.brainWatch(true);   // the states panel needs the brain frames
    },
    onSnapshot(s) {
      renderer.pushSnapshot(s);
      if (s.match) matchPeriod = s.match.period;
      if (s.match && boardEl) {
        const m = s.match;
        const mm = String(Math.floor(m.clockSec / 60)).padStart(2, '0');
        const ss = String(m.clockSec % 60).padStart(2, '0');
        // Team names from the TEAMS frame (game_demo_teams) — James: "should
        // say that in score label".
        const homeName = (teams && teams.home) || 'HOME';
        const awayName = (teams && teams.away) || 'AWAY';
        // Law 7.2: during the half-time interval the clock gives way to the break's countdown (copy in the DB).
        const clockText = intervalLeft > 0
          ? say('board_half_time').replace('{left}', `${Math.floor(intervalLeft / 60)}:${String(intervalLeft % 60).padStart(2, '0')}`)
          : `${mm}:${ss} ${m.period === 2 ? '2H' : '1H'}`;
        boardEl.textContent = `${homeName} ${m.score0} — ${m.score1} ${awayName}   ${clockText}`;
      }
    },
    onRoster(r) {
      roster = r;
      applyIdentities();   // names may have changed (lineup / reload)
      paintWatchList();
      paintStatesList();
      if (brainOn) paintBrainSides();
    },
    onBrain(entries) {
      const span = renderer.historySpan();
      brainHist.push({ tick: span ? span.last : 0, entries });
      if (brainHist.length > 800) brainHist.splice(0, 100);
      if (renderer.replay) return;   // replay shows the past, not this
      brainEntries = entries;
      updateBrainRows();
    },
    onBrainLegend(names) {
      brainLegend = names;
    },
    onStates(v) { if (!renderer.replay) stJobs = v; },
    onMachines(v) { if (!renderer.replay) { stMachines = v; paintStates(); } },
    onPossRead(v) { if (!renderer.replay) stPoss = v; },
    onConceptLegend(map) {
      conceptLegend = map;
    },
    onTeamList(names) {
      teamList = names;
      paintMatchBar();
    },
    onTeams(t) {
      teams = t;
      paintMatchBar();
      paintWatchList();
      paintStatesList();
      if (brainOn) paintBrainSides();
      // Names + position numbers over the players (mig 643): both teams'
      // slot numbers from the club API, names from ROSTER.
      for (const k of Object.keys(teamCache)) delete teamCache[k];
      Promise.all([loadTeam(t.home, true), loadTeam(t.away, true)])
        .then(([h, a]) => { idTeams = [h, a]; applyIdentities(); paintWatchList(); loadPlans(t.home, t.away, h, a); })
        .catch(() => { idTeams = null; applyIdentities(); });
      // The teams' own kits (mig 639): recolour and rebuild the figures.
      if ((t.kits && (t.kits[0] || t.kits[1])) || t.officialKit || (t.keeperKits && (t.keeperKits[0] || t.keeperKits[1]))) {
        // Law 4.3 (mig 5377): the keepers' and officials' kits ride along when the server sends them.
        PlayerFigure.setKits(t.kits && t.kits[0], t.kits && t.kits[1],
                             { homeGk: t.keeperKits && t.keeperKits[0], awayGk: t.keeperKits && t.keeperKits[1], official: t.officialKit });
        for (const f of (renderer.figures || [])) f.build(f.home, f.keeper);
      }
    },
    onEvent(ev) {
      if (ev.eventType === 17) { whistle(0.5); toast(say('ev_abandoned'), 4000); return; }   // Law 3: a side below seven
      // Tackles (8/9) fire dozens of times a match — not toast-worthy. Cards (15/16) come with DISCIPLINE (onDiscipline).
      if (!EVENT_NAMES[ev.eventType]) return;
      // G5.113: shown when the picture gets there — it runs leadTicks behind live (0.67 s watching).
      const lag = renderer.leadTicks() * 1000 / ((renderer.tickRate || 30) * (renderer.speed || 1));
      if (lag > 50 && !ev.__late) { setTimeout(() => this.onEvent({ ...ev, __late: true }), lag); return; }
      const name = EVENT_NAMES[ev.eventType];
      whistle(ev.eventType === 1 || ev.eventType === 6 || ev.eventType === 7 || ev.eventType === 13 ? 0.5 : 0.14);   // G5.2
      if (ev.eventType === 1) {
        renderer.goalFlash();
        renderer.celebrate(ev.team);
        toast(`⚽ ${name}`, 3000);
      } else {
        const side = ev.eventType === 13 ? (ev.team === 0 ? ' — penalty home' : ' — penalty away')
          : ev.eventType === 10 || ev.eventType === 12
          ? (ev.team === 0 ? ' — free kick home' : ' — free kick away')
          : ev.eventType <= 5 ? (ev.team === 0 ? ' — home' : ' — away') : '';
        toast(`${name}${side}`, 2000);
      }
    },
    onClose() {
      // Come back by ourselves (phones sleep, wifi blips).
      statusEl.textContent = 'connection lost — reconnecting…';
      giveBack(true);   // claims die with the socket
      scheduleReconnect();
    },
  });

  // A tap on a man does one thing: while WATCH is picking, the camera takes him.
  // While 🎮 TAKE OVER is picking, the tap takes him instead.
  function pickAt(x, y) {
    if (!hello || !(watchPicking || takePicking)) return;
    const slot = renderer.pickSlot(x, y);
    if (slot === null) return;
    if (takePicking) takeOver(slot);
    else setWatch(slot);
  }

  // A click/tap picks — unless it turned into a camera drag.
  canvas.addEventListener('click', (e) => {
    if (renderer.rig.dragged) { renderer.rig.dragged = false; return; }
    pickAt(e.clientX, e.clientY);
  });
  let tapStart = null;
  canvas.addEventListener('touchstart', (e) => {
    const t = e.touches[0];
    tapStart = (e.touches.length === 1 && t) ? { x: t.clientX, y: t.clientY } : null;
  });
  canvas.addEventListener('touchend', (e) => {
    const t = e.changedTouches[0];
    if (tapStart && t && !renderer.rig.dragged &&
        Math.hypot(t.clientX - tapStart.x, t.clientY - tapStart.y) < 8)
      pickAt(t.clientX, t.clientY);
    tapStart = null;
    renderer.rig.dragged = false;
  });

  // Camera: C or the CAM button cycles TV / FREE / BEHIND / TOP; any
  // drag rotates (free orbit), wheel or pinch zooms.
  const camBtn = document.getElementById('btn-cam');
  renderer.rig.onModeChange = (label) => {
    if (camBtn) camBtn.textContent = 'CAM ' + label;
    if (viewMenu) viewMenu.paint();
  };
  if (camBtn) {
    camBtn.textContent = 'CAM ' + renderer.rig.label();
    camBtn.addEventListener('click', () => renderer.rig.cycle());
    camBtn.addEventListener('touchstart', (e) => {
      e.preventDefault(); e.stopPropagation(); renderer.rig.cycle();
    });
  }
  // FOLLOW button or V: stop the camera tracking the ball so it can be
  // parked and panned (drag) anywhere on the site.
  const followBtn = document.getElementById('btn-follow');
  const toggleFollow = () => {
    renderer.rig.setFollow(!renderer.rig.follow);
    if (followBtn) {
      followBtn.textContent = renderer.rig.follow ? 'FOLLOW ON' : 'FOLLOW OFF';
      followBtn.style.background = renderer.rig.follow ? '' : 'rgba(255,204,0,.5)';
    }
  };
  // 2D: a drag pans the view and turns follow off; the button says so.
  renderer.onFollowLost = () => {
    if (followBtn) { followBtn.textContent = 'FOLLOW OFF'; followBtn.style.background = 'rgba(255,204,0,.5)'; }
  };
  // 2D / 3D (boot.js): this device's choice, then a reload into the other view.
  const viewBtn = document.getElementById('btn-view');
  if (viewBtn) {
    viewBtn.textContent = VIEW_2D ? '3D VIEW' : '2D VIEW';
    const flipView = (e) => {
      e.preventDefault(); e.stopPropagation();
      const next = VIEW_2D ? '3d' : '2d';
      try { localStorage.setItem('fh.game.view', next); } catch (err) { /* the URL carries it */ }
      const u = new URL(location.href);
      u.searchParams.set('view', next);
      location.href = u.toString();
    };
    viewBtn.addEventListener('click', flipView);
    viewBtn.addEventListener('touchstart', flipView);
  }
  if (followBtn) {
    followBtn.addEventListener('click', toggleFollow);
    followBtn.addEventListener('touchstart', (e) => {
      e.preventDefault(); e.stopPropagation(); toggleFollow();
    });
  }
  // WATCH (James, 10/30: "start focusing on individual players … focus on 1
  // player at a time with cam too"): the list or a tap on the pitch puts the
  // camera on one man without claiming him — a moving man is hard to hit, so
  // the list is the sure way. [ and ] step through them, 7 is the camera.
  const watchBar = document.createElement('div');
  watchBar.className = 'game-only';
  watchBar.dataset.hud = 'watch';
  watchBar.style.cssText = 'position:fixed;right:12px;top:284px;width:150px;z-index:20;' +
    'display:flex;flex-direction:column;gap:4px;';
  const watchSel = document.createElement('select');
  watchSel.setAttribute('aria-label', 'Watch one player');
  watchSel.style.cssText = 'width:100%;height:34px;border-radius:10px;border:0;padding:0 6px;' +
    'font:700 11px system-ui,sans-serif;background:rgba(10,14,20,.7);color:#fff;';
  const watchTap = document.createElement('button');
  watchTap.type = 'button';
  watchTap.textContent = 'TAP TO WATCH';
  watchTap.style.cssText = 'height:30px;border:0;border-radius:10px;cursor:pointer;' +
    'font:700 10px system-ui,sans-serif;background:rgba(10,14,20,.55);color:#fff;';
  watchBar.append(watchSel, watchTap);
  shieldKeys(watchBar);
  document.body.appendChild(watchBar);
  function paintWatchList() {
    const names = [(teams && teams.home) || 'Home', (teams && teams.away) || 'Away'];
    const was = watchSel.value;
    let h = '<option value="">Watch a player…</option>';
    [0, 1].forEach((team) => {
      h += `<optgroup label="${esc(names[team])}">`;
      for (const i of teamSlots(team)) {
        const k = i - teamSlots(team)[0];
        const nums = idTeams && idTeams[team] && idTeams[team].numbers;
        const n = (roster[i] && roster[i].number) || (nums && nums[k]);
        const num = n ? '#' + n + ' ' : '';
        h += `<option value="${i}">${esc(num + slotName(i))}</option>`;
      }
      h += '</optgroup>';
    });
    watchSel.innerHTML = h;
    watchSel.value = was;
  }
  function setWatch(slot) {
    watchPicking = false;
    paintWatchTap();
    renderer.setWatchSlot(slot);
    watchSel.value = slot === null ? '' : String(slot);
    if (slot !== null) renderer.rig.setMode('watch');
    else if (renderer.rig.mode === 'watch') renderer.rig.setMode('broadcast');
  }
  function paintWatchTap() {
    watchTap.style.background = watchPicking ? '#00e5ff' : 'rgba(10,14,20,.55)';
    watchTap.style.color = watchPicking ? '#0b1c3d' : '#fff';
  }

  // ── Take over a player (James 12/03: "at least option to take them over" · "the human part is
  // not a priority it just needs to be able to be done"). Off by default: the match still just
  // plays. 🎮 TAKE OVER takes the man you're watching, or lets you tap one; his decisions are then
  // yours (the server's claim, PROTOCOL.md 0x30), his ratings and body stay his. Esc or 🤖 GIVE
  // BACK hands him back to his brain. One player at a time. Words: message_templates kind game_play.
  const playCopy = new Map();
  const say = (tier) => playCopy.get(tier) || tier;
  fetch('/api/messages/templates/copy', { headers: authHeaders() })
    .then((r) => r.json())
    .then((j) => {
      for (const t of ((j.data || {}).templates || [])) if (t.kind === 'game_play') playCopy.set(t.tier, t.body || '');
      paintTake();
      paintControls();
    })
    .catch(() => {});
  const input = new GameInput(document.getElementById('joystick'), document.getElementById('joystick-knob'));
  let canPlay = false;        // HELLO's player capability
  let mySlot = null;          // the one man you hold
  let takePicking = false;    // the next tap on a man takes him
  let intentTimer = null;
  input.onRelease = () => giveBack();

  // Law 7.2 (mig 5379): a human in the match (or an admin) may end the half-time interval early.
  let intervalLeft = 0;
  const readyBtn = document.createElement('button');
  readyBtn.type = 'button';
  readyBtn.className = 'game-only';
  readyBtn.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);top:calc(env(safe-area-inset-top, 0px) + 48px);z-index:26;' +
    'display:none;height:34px;padding:0 14px;border:0;border-radius:10px;cursor:pointer;' +
    'font:700 12px system-ui,sans-serif;background:#ffcc00;color:#0b1c3d;';
  document.body.appendChild(readyBtn);
  readyBtn.addEventListener('click', () => net.readySecondHalf());
  function paintReady() {
    readyBtn.textContent = say('btn_ready_2h');
    readyBtn.style.display = intervalLeft > 0 && (mySlot !== null || isAdmin) ? '' : 'none';
  }
  const takeBtn = document.createElement('button');
  takeBtn.type = 'button';
  takeBtn.style.cssText = 'height:30px;border:0;border-radius:10px;cursor:pointer;display:none;' +
    'font:700 10px system-ui,sans-serif;background:rgba(10,14,20,.55);color:#fff;';
  watchBar.appendChild(takeBtn);
  takeBtn.addEventListener('click', () => {
    if (mySlot !== null) { giveBack(); return; }
    if (renderer.watchSlot !== null && renderer.watchSlot !== undefined) { takeOver(renderer.watchSlot); return; }
    takePicking = !takePicking;
    if (takePicking && watchPicking) { watchPicking = false; paintWatchTap(); }
    paintTake();
  });
  function paintTake() {
    paintReady();   // taking / giving back a man changes who may end the interval
    takeBtn.style.display = canPlay ? '' : 'none';
    takeBtn.textContent = mySlot !== null ? say('btn_give_back') : takePicking ? say('btn_take_pick') : say('btn_take');
    takeBtn.style.background = mySlot !== null ? '#ffcc00' : takePicking ? '#00e5ff' : 'rgba(10,14,20,.55)';
    takeBtn.style.color = mySlot !== null || takePicking ? '#0b1c3d' : '#fff';
  }

  // The controls card (hideable; this device remembers) and the touch action buttons.
  const isTouch = 'ontouchstart' in window;
  const ctl = document.createElement('div');
  ctl.className = 'game-only';
  ctl.style.cssText = 'position:fixed;left:50%;transform:translateX(-50%);bottom:calc(env(safe-area-inset-bottom, 0px) + 12px);z-index:25;display:none;' +   // bottom centre: the brain panels own the corners
    
    'background:rgba(11,28,61,.88);color:#f4f6fb;border:1px solid rgba(255,204,0,.45);border-radius:10px;padding:8px 10px;' +
    'font:12px system-ui,sans-serif;max-width:min(260px, calc(100vw - 24px));';
  document.body.appendChild(ctl);
  const btnCol = document.createElement('div');
  btnCol.className = 'game-only';
  btnCol.style.cssText = 'position:fixed;right:12px;bottom:calc(env(safe-area-inset-bottom, 0px) + 12px);z-index:25;' +
    'display:none;flex-direction:column;gap:8px;';
  document.body.appendChild(btnCol);
  let ctlHidden = false;
  try { ctlHidden = localStorage.getItem('fh.game.controlsHidden') === '1'; } catch (e) { /* this visit only */ }
  const KEY_NAME = { ' ': 'Space' };
  function paintControls() {
    const on = mySlot !== null;
    const name = on ? slotName(mySlot) : '';
    if (!on) { ctl.style.display = 'none'; btnCol.style.display = 'none'; return; }
    ctl.style.display = '';
    const row = (k, v) => `<div style="display:flex;gap:8px;margin:2px 0;"><b style="flex:0 0 74px;color:#ffcc00;">${esc(k)}</b><span>${esc(v)}</span></div>`;
    const head = `<div style="display:flex;justify-content:space-between;gap:8px;align-items:center;">` +
      `<b>${esc(say('card_title').replace('{name}', name))}</b>` +
      `<button type="button" data-ctl="toggle" style="all:unset;cursor:pointer;color:#ffcc00;font-weight:700;">${esc(ctlHidden ? say('card_show') : say('card_hide'))}</button></div>`;
    ctl.innerHTML = head + (ctlHidden ? '' :
      row(say('key_move'), say('do_move')) +
      GameInput.ACTIONS.map((a) => row(KEY_NAME[a.key] || a.key.toUpperCase(), say(a.tier))).join('') +
      row('Esc', say('do_give_back')) +
      `<div style="opacity:.7;margin-top:4px;">${esc(say(isTouch ? 'card_note_touch' : 'card_note'))}</div>`);
    ctl.querySelector('[data-ctl="toggle"]').onclick = () => {
      ctlHidden = !ctlHidden;
      try { localStorage.setItem('fh.game.controlsHidden', ctlHidden ? '1' : '0'); } catch (e) { /* fine */ }
      paintControls();
    };
    if (!isTouch) return;
    btnCol.style.display = 'flex';
    btnCol.innerHTML = GameInput.ACTIONS.map((a) =>
      `<button type="button" data-act="${a.id}" style="width:64px;height:64px;border-radius:50%;border:2px solid rgba(255,255,255,.4);` +
      `background:rgba(255,255,255,.12);color:#f4f6fb;font:700 11px system-ui,sans-serif;touch-action:none;">${esc(say(a.tier))}</button>`).join('');
    btnCol.querySelectorAll('[data-act]').forEach((b) => {
      const fire = (e) => { e.preventDefault(); e.stopPropagation(); input.fire(Number(b.dataset.act)); };
      b.addEventListener('touchstart', fire);
      b.addEventListener('click', fire);
    });
  }

  function takeOver(slot) {
    if (!canPlay || slot === null) return;
    if (mySlot !== null && mySlot !== slot) net.release(mySlot);
    mySlot = slot;
    takePicking = false;
    net.claim(slot);
    renderer.setMySlots(new Set([slot]), slot);   // the gold ring
    setWatch(slot);                               // the camera rides with him
    input.setEnabled(true);
    if (intentTimer) clearInterval(intentTimer);
    // At tick rate: the server takes the last intent before each tick. [QUAKE]
    intentTimer = setInterval(() => {
      if (mySlot === null) return;
      const v = renderer.screenToPitch(input.vector());   // "up" = away from the camera
      net.intent(mySlot, v.x, v.y, input.consumeAction());
    }, 1000 / ((hello && hello.tickRate) || 30));
    paintTake();
    paintControls();
  }
  // Back to his brain (the server's AI takes him the next tick). `quiet` = the socket is gone.
  function giveBack(quiet) {
    if (intentTimer) { clearInterval(intentTimer); intentTimer = null; }
    if (mySlot !== null && !quiet) { net.intent(mySlot, 0, 0, 0); net.release(mySlot); }
    mySlot = null;
    takePicking = false;
    input.setEnabled(false);
    renderer.setMySlots(new Set(), null);
    paintTake();
    paintControls();
  }
  watchSel.addEventListener('change', () => {
    setWatch(watchSel.value === '' ? null : Number(watchSel.value));
    if (watchSel.value !== '') setStatesSlot(Number(watchSel.value));
    watchSel.blur();   // or WASD and the digit keys go to the list
  });
  watchTap.addEventListener('click', () => {
    watchPicking = !watchPicking;
    if (watchPicking && takePicking) { takePicking = false; paintTake(); }
    paintWatchTap();
  });
  window.addEventListener('keydown', (e) => {
    if (e.key !== '[' && e.key !== ']') return;
    const n = (hello && hello.slotCount) || roster.length || 22;
    const cur = renderer.watchSlot;
    const step = e.key === ']' ? 1 : -1;
    setWatch(cur === null ? (step > 0 ? 0 : n - 1) : (cur + step + n) % n);
  });
  // Zoom: +/− buttons (hold repeats), + / − / = keys; wheel and pinch
  // are handled by the rig itself. 1–6 pick a camera directly.
  const zoomBy = (f) => renderer.rig.zoom(f);
  for (const [id, f] of [['btn-zoom-in', 0.85], ['btn-zoom-out', 1 / 0.85]]) {
    const el = document.getElementById(id);
    if (!el) continue;
    let rep = null;
    const start = (e) => {
      e.preventDefault(); e.stopPropagation();
      zoomBy(f);
      rep = setInterval(() => zoomBy(f), 120);
    };
    const stop = () => { if (rep) clearInterval(rep); rep = null; };
    el.addEventListener('mousedown', start);
    el.addEventListener('touchstart', start);
    for (const ev of ['mouseup', 'mouseleave', 'touchend', 'touchcancel'])
      el.addEventListener(ev, stop);
  }
  // The Lighthouse site model, its pitch planner and the Practice / Barn / Rodeo modes left
  // this page on 11/24 (lighthouse-site.html, js/game/site-client.js): the match is played
  // on a plain pitch.
  // ☰ View (James 11/10): everything beyond field, ball, players and refs is opt-in, and every
  // floating control can be hidden; the menu carries camera and brain so nothing is lost.
  viewMenu = window.ViewMenu ? new window.ViewMenu({
    renderer,
    cam: { label: () => renderer.rig.label(), cycle: () => renderer.rig.cycle(), zoom: zoomBy,
           follow: () => renderer.rig.follow, toggleFollow },
    brain: { on: () => brainOn, toggle: () => setBrainOn(!brainOn) },
  }) : null;
  if (viewMenu) { viewMenu.apply(); viewMenu.paint(); }
  const CAMS = ['broadcast', 'ball', 'third', 'first', 'top', 'orbit', 'watch'];
  window.addEventListener('keydown', (e) => {
    const k = e.key.toLowerCase();
    if (k === 'c' && !e.repeat) renderer.rig.cycle();
    if (k === 'v' && !e.repeat) toggleFollow();
    if (k === '+' || k === '=') zoomBy(0.85);
    if (k === '-' || k === '_') zoomBy(1 / 0.85);
    if (k >= '1' && k <= '7' && !e.repeat) renderer.rig.setMode(CAMS[+k - 1]);
    // Replay frame steps: , and . (a second with shift: < and >).
    if (renderer.replay && (k === ',' || k === '<')) stepReplay(k === '<' ? -30 : -1);
    if (renderer.replay && (k === '.' || k === '>')) stepReplay(k === '>' ? 30 : 1);
  });

  function loop() {
    renderer.frame();
    if (viewMenu) viewMenu.tick();
    if (renderer.replay) { syncReplayBar(); syncReplayBrain(); }
    // Stale-socket watchdog: a dead TCP path can go minutes without a
    // close event. No snapshot for 4 s while "open" → force the close
    // path, which reconnects.
    if (renderer.lastSnapshotAt &&
        performance.now() - renderer.lastSnapshotAt > 4000 &&
        net.ws && net.ws.readyState === WebSocket.OPEN) {
      renderer.lastSnapshotAt = 0;
      try { net.ws.close(); } catch (e) {}
    }
    requestAnimationFrame(loop);
  }

  statusEl.textContent = 'connecting…';
  net.connect();
  loop();

  // Debug handle for automated testing and console poking — reads state,
  // never owns it (the server stays authoritative regardless).
  window.__game = { renderer, net, pickAt, input, takeOver, giveBack,
                    get hello() { return hello; } };
})();
