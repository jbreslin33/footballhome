// EventScreen — the base class of every opened calendar event (owner
// 2026-10-27: "same behaviour for practice and game except where we have to
// differ … base class is event … then game or practice child").
//
//   EventScreen         #event      any event: header + type pills, the big
//   │                               pill row (lib/event-pills.js), 👥 All
//   │                               Players — RSVP cards, ✓/✗ override,
//   │                               attendance P/A/L/E, reminders (FH Texter
//   │                               or the texting app), 🎟 Invites, 🚗
//   │                               carpool — and the 15 s live refresh
//   ├── PracticeScreen  #practice   + 🎽 Groups / Teams and 📝 Practice Plan
//   │                               (🔶 Cones inside)       screens/practice.js
//   └── GameCenterScreen #game-center  its own four-pill row, lineup,
//                                   posts, opponent contacts — keeps its
//                                   own player cards until they fold in
//                                                      screens/game-center.js
//
// The week calendar that opens them is screens/event-center.js; it routes a
// tap by kind through EventKindSwitch.open.
//
// Doors (params):
//   { event: ev }    an event object from GET /api/calendar/upcoming
//   { fhEventId: n } just the id — read from GET /api/calendar/events/:id
//
// Tools: GET|POST|DELETE /api/calendar/events/:id/attendance,
// GET|POST /api/calendar/events/:id/invites  DELETE …/invites/:personId,
// POST|DELETE /api/calendar/rsvp (admin override), /api/rsvp-board/remind*.
// Who may mark or invite is decided per event by the backend (can_mark —
// CalendarController::isEventCoachOrAdmin); without it the page is
// read-only.  Invite and reminder messages are built server-side from
// message_templates.
class EventScreen extends Screen {
  static get ATTENDANCE() {
    return [
      { id: 'present', letter: 'P', label: 'Present', color: '#22c55e' },
      { id: 'absent',  letter: 'A', label: 'Absent',  color: '#ef4444' },
      { id: 'late',    letter: 'L', label: 'Late',    color: '#f59e0b' },
      { id: 'excused', letter: 'E', label: 'Excused', color: '#64748b' },
    ];
  }

  constructor(navigation, auth) {
    super(navigation, auth);
    this.ev       = null;      // the open event
    this.pill     = 'players'; // the lit big pill — players (+ invites), and whatever the kind adds
    this.att      = null;      // {viewer, me, roster: Map(person_id -> {status})}
    this.invites  = null;      // {invites, candidates} | {error}
    this.saving   = new Set(); // "att:<pid>" / "inv:<pid>" in flight
    this.error    = null;
    // 🚗 Carpool — the same shared CarpoolPanel component Game Center
    // mounts for games (migs 601/608/609).
    this.carpoolPanel = new CarpoolPanel(this.auth, {
      fhEventId: () => (this.ev ? this.ev.fh_event_id : null),
      rerender: () => this._render(),
      toast: (m) => { this.cpError = m; this._render(); setTimeout(() => { this.cpError = null; this._render(); }, 4000); },
      escapeHtml: (t) => this.escapeHtml(t),
      fold: (key, title, body) => this.panelFoldHtml(key, title, body),
    });
    this.cpError  = null;
    // 🏋️ Session / 🔥 Warm-up — the exercises from the team's session plan
    // (mig 5020): practices on their 📝 pill, games under ☰.
    this.sessionPanel = new SessionPlanPanel(this.auth, {
      fhEventId: () => (this.ev ? this.ev.fh_event_id : null),
      rerender: () => this._render(),
      escapeHtml: (t) => this.escapeHtml(t),
      fold: (key, title, body) => this.panelFoldHtml(key, title, body),
      goTo: (screen, params) => this.navigation.goTo(screen, params),
    });
    this.rsvpNote = {};        // person_id → last override error, on their card
    this.remindNote = {};      // person_id → last reminder error, on their card
    this.remindOk = {};        // person_id → "📱 Sent from …" after an FH Texter send
    this.relay = null;         // FH Texter {device, today, cap} — admins only
    this.groupNote = '';       // the 📣 bar's result line (html)
    this.coachGroupNote = '';  // the same, for the Coaches section's bar
    this.folds    = new Map(); // 'noresponse' / 'notgoing' → open?  (kept across refreshes)
  }

  // ── what a kind adds (children override) ──────────────────────────
  // The big pill row: [{ key, icon, title, accent }].  Any event has its
  // players; a child adds its own moments.  Titles are DB copy (mig 751).
  pills(_ev) {
    const cp = (tier, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier)) || fb;
    return [{ key: 'players', icon: '👥', title: cp('pill_players', 'All Players'), accent: '#3b82f6' }];
  }

  // The panels on a lit pill (lib/panel.js, slice 4): each names the lowest
  // viewer tier that gets it, so a coach's page is the player's page plus
  // the coach panels and nothing moves.  Children add theirs around super.
  panels(key) {
    if (key !== 'players') return [];
    return [
      new Panel({ key: 'event_graphics', applies: (s) => s._graphics().length > 0, html: (s) => s._graphicsHtml() }),   // 🖼 flyer (mig 1584)
      new Panel({ key: 'team_card', html: (s) => s._teamCardHtml() }),   // the graphic
      new Panel({ key: 'coming',  html: (s) => s._comingHtml(),
                  label: () => (window.MessageCopy && MessageCopy.block('event_center', 'menu_coming')) || '👥 Who\'s coming' }),
      new Panel({ key: 'jobs',    minTier: 'coach', html: (s) => s._jobsHtml() }),
      new Panel({ key: 'invites', minTier: 'coach', applies: (s) => !s._isPast(s.ev),
                  html: (s) => s.panelFoldHtml('invites', '🎟 Invites', s._invitesHtml()) }),
      // In the card's column (540), like the game page's tools.
      new Panel({ key: 'carpool', applies: (s) => s.hasCarpool(),
                  html: (s) => { const h = s.carpoolPanel.html(); return h ? `<div style="max-width:540px; margin:10px auto 0;">${h}</div>` : ''; } }),
      new Panel({ key: 'session', applies: (s) => !!s.ev && s.ev.kind === 'match', html: (s) => s.sessionPanel.html(),
                  label: () => (window.MessageCopy && MessageCopy.block('exercises', 'ev_warmup')) || '🔥 Warm-up' }),
    ];
  }

  // The body under a lit pill = its panels this viewer reaches, in order.
  pillHtml(key) { return this._renderPanels(this.panels(key)); }

  // ── 🗂 The event card — every kind's graphic (owner 11/18: the page is
  // the graphic, the rest in ☰).  Barn night, meeting, camp … get it as
  // is; PracticeScreen names itself PRACTICE / PICKUP and always says
  // Indoor / Outdoor.  GameCenterScreen draws its own game card.
  // 🚗 Carpool stays on the page under the graphic, not in ☰ (owner
  // 12/05: "we need the carpool functionality on the game center … and
  // practice center") — a closed fold whose title counts cars and asks.
  graphicPanels()  { return ['event_graphics', 'team_card', 'carpool']; }
  // 🖼 Pictures on the event (fh_event_graphics, mig 1584 — owner 11/19 "put
  // barn night graphic from insta for the cal event so players know its barn
  // night"): each one full width atop the card, tap opens it full size.
  _graphics() { return Array.isArray(this.ev && this.ev.graphics) ? this.ev.graphics.filter(g => g && g.url) : []; }
  _graphicsHtml() {
    const cp = (t, fb) => (window.MessageCopy && MessageCopy.block('event_center', t)) || fb;
    // A linked graphic (mig 1594 — Barn Night tickets) opens its link; else the picture full size.
    return this._graphics().map(g => `<a href="${this.escapeHtml(g.link || g.url)}" target="_blank" rel="noopener"
        title="${this.escapeHtml(g.link ? cp('graphic_link', 'Tap for tickets') : cp('graphic_open', 'Tap to open full size'))}"
        style="display:block; max-width:540px; margin:0 auto 12px;"><img src="${this.escapeHtml(g.url)}" alt="${this.escapeHtml(g.title || '')}" loading="lazy"
        style="display:block; width:100%; height:auto; border-radius:12px; border:1px solid var(--border-color, #374151);"></a>`).join('');
  }
  _cardKindWord() {
    const k = String((this.ev && this.ev.kind) || 'event');
    return (k === 'barn night' ? 'Barn Night' : k).toUpperCase();
  }
  _cardSetting() { return !!(this.ev && this.ev.setting); }   // Indoor / Outdoor only when the calendar says

  // ── 🗂 The practice card (owner 2026-11-13: "practice needs a graphic
  // like game but auto filled … separate in lineup by age. same with mens
  // practice sep by 'team' apsl or liga 1", then "i like it on pitch", "if
  // col is small then put another under", "if indoor then indoor pitch. if
  // outdoor then outdoor", "in order of highest age to lowest").
  //   look    the men's game card: blue card, gold border, green pitch
  //           band with the halfway line + crest ("start from that theme")
  //   bands   listed by age on ONE pitch — a band per tagged team, oldest
  //           first (U12 → U10 → U8; adult teams keep the event's order),
  //           players as pills in the team colour, smaller as the count grows
  //   who     every Going player under his team among the event's tagged
  //           teams (rsvps.team_ids); a man on two (APSL + L1) once, under
  //           the first he is a Regular on, +L1; Going on none of them (invites) → 'Invited'.
  //           Coaches a foot line, never counted.  Indoor/outdoor in the
  //           date line (ev.setting, mig 931).
  _teamCardHtml() {
    const ev = this.ev;
    const rsvps = Array.isArray(ev && ev.rsvps) ? ev.rsvps : [];
    const going = rsvps.filter(r => r && r.response === 'yes' && !r.suspension);
    // Marked Present / Late without saying Going (No response or Not going)
    // → on the pitch too, the box tagged with what they said (owner 11/19
    // "if we say that a player attended who was no response or not going we
    // need to put them on pitch. but show that they set not going but went").
    const came = this._cardCame();
    // The card is always drawn, so when / where (and GOING / NOT GOING) are on
    // the page with nobody going yet.
    const cp = (tier, fb, tokens = {}) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens))
      || fb.replace(/\{(\w+)\}/g, (m, k) => (k in tokens ? tokens[k] : m));
    const esc = (t) => this.escapeHtml(String(t == null ? '' : t));
    const indoor = ev.setting === 'indoor';
    const age = (t) => { const m = /U(\d+)/i.exec(t.short_label || t.label || t.name || ''); return m ? Number(m[1]) : 99; };
    const teams = (Array.isArray(ev.teams) ? ev.teams : []).map((t, i) => ({ t, i }))
      .sort((a, b) => age(b.t) - age(a.t) || a.i - b.i).map(x => x.t);   // oldest first
    const byId = new Map(teams.map(t => [Number(t.id), t]));
    const first = (r) => String(r.name || r.first_name || '?').trim().split(/\s+/)[0];
    const short = (r) => {
      const parts = String(r.name || [r.first_name, r.last_name].filter(Boolean).join(' ') || '?').trim().split(/\s+/);
      return parts.length > 1 ? `${parts[0]} ${parts[parts.length - 1][0]}.` : parts[0];
    };
    // The box carries the whole name (owner 11/19 "put their whole name").
    const full = (r) => String(r.name || [r.first_name, r.last_name].filter(Boolean).join(' ') || '?').trim();
    const blocks = new Map(teams.map(t => [Number(t.id), { team: t, rows: [] }]));
    const other = { team: { short_label: cp('card_other', 'Invited'), color: '#f59e0b', field_size: 11 }, rows: [] };
    const players = going.filter(r => !r.is_coach).concat(came);
    for (const r of players) {
      // A team he is a Regular on before one he is only a 🪑 Reserve on
      // (rsvps.reserve_team_ids — owner 11/20, Asif: Regular L1 + Reserve
      // APSL → "put him under liga 1"), then the card's team order.
      const res = new Set((Array.isArray(r.reserve_team_ids) ? r.reserve_team_ids : []).map(Number));
      const mine = (Array.isArray(r.team_ids) ? r.team_ids : []).map(Number).filter(id => byId.has(id))
        .sort((a, b) => (res.has(a) - res.has(b)) || (teams.indexOf(byId.get(a)) - teams.indexOf(byId.get(b))));
      (mine.length ? blocks.get(mine[0]) : other).rows.push({ r, also: mine.slice(1).map(id => byId.get(id).short_label || '').filter(Boolean),
        said: r.response === 'yes' ? null : r.response === 'no' ? 'no' : 'noresp' });
    }
    const list = [...blocks.values(), other].filter(b => b.rows.length);
    const color = (t) => (/^#[0-9a-f]{6}$/i.test((t && t.color) || '') ? t.color : '#64748b');
    for (const b of list) b.rows.sort((x, y) => short(x.r).localeCompare(short(y.r)));
    // Listed by age on the pitch (owner 2026-11-13 "on the graphic now
    // list them by age. make the player pills smaller if needed"): one band
    // per team, oldest first (U12 → U10 → U8; adult teams keep the event's
    // order), its players as pills in the team colour, smaller as the count
    // grows so everyone fits.  Halfway line + crest between the bands.
    // Boxes, like the game card (owner 11/19 "make the practice look like
    // game with boxes"): name on top, the team colour as the border.  A
    // practice has no criterion to show, so for staff the box carries the
    // roll instead — P / A / L / E on its front from the event's day on
    // ("needs an easy way to do attendance right on front of box"); a
    // marked box takes the status colour.  The name stays a tap → the
    // person sheet.
    const band = (b) => {
      const c = color(b.team);
      return `<div style="padding:4px 0;">
          <div style="display:flex; align-items:center; justify-content:center; gap:8px; margin-bottom:5px;">
            <span style="font-size:13px; letter-spacing:3px; font-weight:800; text-transform:uppercase;">${esc(b.team.short_label || b.team.label || b.team.name)}</span>
            <span style="font-size:13px; font-weight:800; color:#f5d442;">${b.rows.length}</span></div>
          <div style="display:flex; flex-wrap:wrap; justify-content:center; gap:10px 6px; padding-top:4px;">
            ${b.rows.map(x => this._cardBoxHtml(x.r, full(x.r), c, x.also, x.said)).join('')}
          </div></div>`;
    };
    const line = '<div style="flex:1;height:2px;background:rgba(255,255,255,0.35);"></div>';
    const halfway = `<div style="display:flex; align-items:center; gap:8px; margin:6px 0;">${line}
        <div style="width:40px;height:40px;border-radius:50%;flex-shrink:0;box-sizing:border-box;border:2px solid rgba(255,255,255,0.5);background:#fff;display:flex;align-items:center;justify-content:center;">
          <img src="images/lighthouse-1893-crest.png" style="max-width:28px;max-height:28px;object-fit:contain;" alt=""></div>${line}</div>`;
    const bands = list.map(band);
    if (bands.length > 1) bands.splice(Math.ceil(bands.length / 2), 0, halfway); else bands.push(halfway);
    const pitch = `<div style="margin:0 -28px; padding:10px 10px; box-sizing:border-box; background:${indoor ? '#1f6f43' : '#15803d'};
        border-top:2px solid rgba(255,255,255,0.35); border-bottom:2px solid rgba(255,255,255,0.35);">${bands.join('')}</div>`;
    const coaches = going.filter(r => r.is_coach);
    const when = [this._when(ev), EventLabels.timesLine(ev)].filter(Boolean).join(' · ');
    return `<div style="max-width:540px; margin:0 auto var(--space-3); box-sizing:border-box; border:4px solid #f5d442;
                 background:linear-gradient(160deg, #0033a0 0%, #003fbf 30%, #0044cc 55%, #002080 100%);
                 color:#fff; text-align:center; padding:20px 28px 16px; overflow:hidden; box-shadow:0 10px 34px rgba(0,0,0,0.35);
                 font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;">
        <div style="font-size:12px; text-transform:uppercase; letter-spacing:5px; font-weight:700; margin-bottom:8px;">${esc(cp('card_title', 'LIGHTHOUSE · {kind}', { kind: this._cardKindWord() }))}</div>
        <div style="font-size:15px; font-weight:600; line-height:1.3; color:rgba(255,255,255,0.95); margin-bottom:6px;">${esc(when)}${ev.location ? ` · ${esc(ev.location)}` : ''}${this._cardSetting() ? ` · ${esc(cp(indoor ? 'card_indoor' : 'card_outdoor', indoor ? 'Indoor' : 'Outdoor'))}` : ''}</div>
        <div data-wx-event="${ev.fh_event_id}" data-wx-card="15"></div>
        ${this._availOnGraphic() ? `<div style="margin:4px 0 8px;">${this._myAvailBlockHtml()}</div>` : ''}
        ${this._contactPillHtml()}
        ${pitch}
        <div style="margin-top:8px; font-size:13px; letter-spacing:3px; color:#4ade80; font-weight:700; text-transform:uppercase;">${esc(coaches.length
          ? cp('card_total_both', '{count} going', { count: this._playersAndCoaches(players.length, coaches.length) })
          : cp('card_total', '{n} going', { n: players.length }))}</div>
        ${this._cardCoachesLine(coaches, '#4ade80')}
        ${this._cardOutHtml()}
      </div>`;
  }

  // One player box on an event card (practice, pickup …): the game card's
  // box look (SocialPostCard live boxes) — dark fill, coloured border, name
  // in bold — plus the roll on its front for staff (_boxAttHtml).
  // said = 'no' | 'noresp' when they came without saying Going: a tag on
  // the box's top edge (✗ said no / – no reply), so the box stays the
  // same size as the rest.
  _cardBoxHtml(r, name, teamColor, also = [], said = null) {
    const pid = Number(r && r.person_id);
    const st = this._boxAttStatus(pid);
    const border = st ? st.color : teamColor;
    const tap = this._cardTapAttr(r);
    // Always two lines — first name, then the rest — so every box is the
    // same size (owner 11/19 "just use 2 lines for all so boxes are
    // consistent in size"); a line too long for the box ends in …
    const words = String(name || '').trim().split(/\s+/);
    const lines = [words[0] || '', words.slice(1).join(' ')];
    const cp = (tier, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier)) || fb;
    const tag = said === 'no' ? { text: cp('card_came_notgoing', '✗ said no'), bg: '#dc2626', fg: '#fff' }
      : said === 'noresp' ? { text: cp('card_came_noresp', '– no reply'), bg: '#facc15', fg: '#422006' } : null;
    return `<div style="position:relative; flex:0 0 104px; min-width:0; box-sizing:border-box; display:flex; flex-direction:column; gap:3px; padding:4px 4px 5px; border-radius:8px; border:2px solid ${border}; background:rgba(0,20,60,0.55);">
        ${tag ? `<span style="position:absolute; top:-9px; left:50%; transform:translateX(-50%); white-space:nowrap; font-size:10px; font-weight:800; line-height:14px; padding:0 6px; border-radius:7px; background:${tag.bg}; color:${tag.fg};">${this.escapeHtml(tag.text)}</span>` : ''}
        <div ${tap}style="font-size:13px; font-weight:800; line-height:1.15; color:#fff; text-shadow:0 1px 1px rgba(0,0,0,0.45);">${lines.map((l, i) => `<div style="white-space:nowrap; overflow:hidden; text-overflow:ellipsis; min-height:1.15em;">${this.escapeHtml(l)}${i === 1 && also.length ? ` <span style="font-size:0.75em; opacity:0.85;">+${this.escapeHtml(also.join(' +'))}</span>` : ''}</div>`).join('')}</div>
        ${this._boxAttHtml(pid)}
      </div>`;
  }

  // The roll on the front of a box — P / A / L / E, the lit one tapped
  // again clears it (the same POST/DELETE as the players list).  Staff
  // (Viewer canMark), people on the attendance roster, once the roll is
  // open (_boxAttOpen: a practice from its day, a game from kick-off).
  _boxAttHtml(personId) {
    if (!personId || !this.att || !this.viewer.canMark() || !this._boxAttOpen()) return '';
    if (!this.att.roster.has(personId)) return '';
    const status = (this.att.roster.get(personId) || {}).status;
    const saving = this.saving.has(`att:${personId}`);
    return `<div style="display:flex; gap:3px;">${EventScreen.ATTENDANCE.map(s => {
      const on = status === s.id;
      return `<button type="button" data-ec-att="${s.id}" data-person-id="${personId}" data-active="${on ? '1' : '0'}" ${saving ? 'disabled ' : ''}title="${on ? `${s.label} — tap to clear` : s.label}"
          style="flex:1 1 0; min-width:0; height:24px; padding:0; border-radius:5px; border:1.5px solid ${s.color}; background:${on ? s.color : 'rgba(0,0,0,0.25)'}; color:${on ? '#fff' : s.color}; font-size:12px; font-weight:900; line-height:1; cursor:${saving ? 'wait' : 'pointer'};">${s.letter}</button>`;
    }).join('')}</div>`;
  }
  // The marked status (ATTENDANCE entry) for the box border — staff only,
  // and only once the roll is open; null otherwise.
  _boxAttStatus(personId) {
    if (!personId || !this.att || !this.viewer.canMark() || !this._boxAttOpen()) return null;
    const status = (this.att.roster.get(personId) || {}).status;
    return EventScreen.ATTENDANCE.find(s => s.id === status) || null;
  }
  _boxAttOpen() { return this._eventDayReached(); }

  // "15 players and 3 coaches" — a list's count when it holds coaches too
  // (owner 11/23 "x players and x coaches going … not going etc"); the
  // player number never includes a coach.  Plain text, not escaped.
  _playersAndCoaches(nPlayers, nCoaches) {
    const cp = (tier, tokens) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens)) || '';
    const word = (n, one, many, fbOne, fbMany) => n === 1 ? (cp(one) || fbOne) : (cp(many, { n }) || `${n} ${fbMany}`);
    const players = word(nPlayers, 'n_player', 'n_players', '1 player', 'players');
    const coaches = word(nCoaches, 'n_coach', 'n_coaches', '1 coach', 'coaches');
    return cp('sec_count_both', { players, coaches }) || `${players} and ${coaches}`;
  }
  // The card's coaches by answer: { going, noResponse, notGoing }.
  _cardCoaches() {
    const coaches = (Array.isArray(this.ev && this.ev.rsvps) ? this.ev.rsvps : []).filter(r => r && r.is_coach);
    return { going: coaches.filter(r => r.response === 'yes'), notGoing: coaches.filter(r => r.response === 'no'),
             noResponse: coaches.filter(r => r.response !== 'yes' && r.response !== 'no') };
  }
  // "Coaches: Luke B., Victor B." — the last line of a card list (each name
  // a tap → the person sheet for staff).
  _cardCoachesLine(list, color = 'rgba(255,255,255,0.9)') {
    if (!list.length) return '';
    const esc = (t) => this.escapeHtml(String(t == null ? '' : t));
    const short = (r) => {
      const parts = String(r.name || [r.first_name, r.last_name].filter(Boolean).join(' ') || '?').trim().split(/\s+/);
      return parts.length > 1 ? `${parts[0]} ${parts[parts.length - 1][0]}.` : parts[0];
    };
    const tpl = (window.MessageCopy && MessageCopy.block('event_center', 'card_coaches', { names: '\u0000' })) || 'Coaches: \u0000';
    return `<div style="font-size:14px; font-weight:600; color:${color}; margin-top:2px;">${tpl.split('\u0000').map(esc).join(list.map(r => `<span ${this._cardTapAttr(r)}>${esc(short(r))}</span>`).join(', '))}</div>`;
  }

  // – No response / ✗ Not going under the card, as the game card has them
  // under its substitutes (owner 11/18 "similar to game").  Each list ends
  // with its coaches and counts them beside the players (owner 11/23).
  _cardOutHtml() {
    const out = this._rsvpOutLists();
    // Those who came anyway are on the pitch now (_cardCame), not here.
    const cameIds = new Set(this._cardCame().map(r => Number(r.person_id)));
    out.noResponse = out.noResponse.filter(r => !cameIds.has(Number(r.person_id)));
    out.notGoing = out.notGoing.filter(r => !cameIds.has(Number(r.person_id)));
    out.notChasing = out.notChasing.filter(r => !cameIds.has(Number(r.person_id)));
    const cp = (tier, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier)) || fb;
    const nameOf = (r) => r.name || [r.first_name, r.last_name].filter(Boolean).join(' ') || '?';
    const last = (r) => String(nameOf(r)).trim().split(/\s+/).slice(-1)[0];
    // Same colours as the game card, names too (owner 11/18): going green
    // (the count line), no response yellow (owner 11/18 "no response should be yellow"), not going red.
    const row = (list, tier, fb, c, coaches = []) => (list.length || coaches.length) ? `
        <div style="margin-top:8px;">
          <div style="font-size:13px; letter-spacing:3px; color:${c}; font-weight:700; text-transform:uppercase;">${this.escapeHtml(`${cp(tier, fb)} (${coaches.length ? this._playersAndCoaches(list.length, coaches.length) : list.length})`)}</div>
          ${list.length ? `<div style="font-size:14px; font-weight:600; line-height:1.3; color:${c}; margin-top:2px;">${[...list].sort((a, b) => last(a).localeCompare(last(b))).map(r => { const t = this._cardTapAttr(r); return (t ? `<span ${t}>${this.escapeHtml(nameOf(r))}</span>` : this.escapeHtml(nameOf(r))) + this._parentsHtml(r); }).join(', ')}</div>` : ''}
          ${this._cardCoachesLine(coaches, c)}
        </div>` : '';
    const coaches = this._cardCoaches();
    // 🪑 Reserves on the graphic too (owner 11/19 "dont hide anythng" →
    // "i cant see it on gprhic"): the event's Reserve rows (ev.inactive
    // standby, unanswered) + never-answered Regulars, as the list below has
    // them; any other non-playing rows stay 💤 Inactive.  🪑 Reserves for
    // everyone (owner 11/19 "show reserves to players view too … so everyone
    // including them know they are possible"); the rest staff only.
    const inactive = (Array.isArray(this.ev && this.ev.inactive) ? this.ev.inactive : [])
      .filter(r => r && r.response !== 'yes' && !cameIds.has(Number(r.person_id)));
    // Never answered = 🪑 Reserves on every team, never 💤 Inactive
    // (owner 11/20 "there should be no inactive right? isn't it all reserves now for all teams?").
    const reserves = inactive.filter(r => r.standby && r.response !== 'no').concat(out.notChasing);
    const inactiveOnly = inactive.filter(r => !r.standby);
    const staff = this.viewer.eventSection('inactive') || this.viewer.eventSection('not_chasing');
    return row(out.noResponse, 'sec_noresp', '– No response', '#facc15', coaches.noResponse) + row(out.notGoing, 'sec_notgoing', '✗ Not going', '#f87171', coaches.notGoing)
      // 🩹 Injured for everyone, on every event's graphic (owner 11/20 "we need
      // to have injured players list on the graphic for all events", mig 1642):
      // no answer of their own → here; Going / Not going → that list for this
      // event only; marked Present / Late → the injury ends (DB trigger).
      // … at the bottom, under every other list (owner 11/20 "injured should be bottom right?")
      + row(reserves, 'sec_standby', '🪑 Reserves', '#93c5fd')
      + (staff ? row(out.suspended, 'sec_suspended_card', '⛔ Suspended', '#fca5a5')
               + row(inactiveOnly, 'sec_inactive', '💤 Inactive', '#94a3b8') : '')
      + row(out.injured.filter(r => !cameIds.has(Number(r.person_id))), 'sec_injured', '🩹 Injured', '#fda4af');
  }


  // ── ☰ extras (Viewer.eventExtrasInMenu — PlayerViewer) ──────────────
  // Owner 11/18: "all the stuff under graphic sould go inside hamburgert"
  // → practice "similar to game … sibling oop wise of game page inheriting
  // from parent".  Every panel but the page's graphic renders hidden, one
  // wrapper each; ☰ lists them (labels = each one's own heading) and a pick
  // shows that one under the graphic.  Children say which panel IS the
  // graphic (graphicPanels) and which to leave out (menuSkipPanels).
  menuSkipPanels() { return []; }
  _extrasInMenu() { return !!(this.ev && window.Viewer && Viewer.account().eventExtrasInMenu); }
  _renderPanels(panels) {
    if (!this._extrasInMenu()) return Panel.render(panels, this);
    const graphic = this.graphicPanels(), skip = this.menuSkipPanels();
    return (panels || []).filter(p => p && p.shownTo(this) && !skip.includes(p.key)).map(p => {
      const h = p.html(this);
      if (!h || graphic.includes(p.key)) return h;
      const label = p.label(this);
      return `<div data-gc-extra="${p.key}"${label ? ` data-menu-label="${this.escapeHtml(label)}"` : ''} style="display:${this._extraOpen === p.key ? 'block' : 'none'};">${h}</div>`;
    }).join('');
  }
  // The big pill row and the 👀 See as / 📷 / 🖨️ chips go into ☰ too
  // (owner 11/18 "yes move pills and see as chips into hamburger"): drawn
  // hidden in a data-ec-menu-nav wrapper, each ☰ item clicks its button,
  // so every screen's own click handler still does the work.  Pills first
  // (the lit one ✓), then the chips, then the panels.
  _menuNavHtml(html) {
    if (!html || !this._extrasInMenu()) return html || '';
    return `<div data-ec-menu-nav style="display:none;">${html}</div>`;
  }
  _menuNavItems() {
    const ATTRS = ['data-ec-pill', 'data-gc-social-pill', 'data-ec-post', 'data-ec-see-as', 'data-gc-post-insta'];
    const btns = [...this.element.querySelectorAll('[data-ec-menu-nav] button')];
    const pills = btns.filter(b => b.getAttribute('role') === 'tab'), rest = btns.filter(b => b.getAttribute('role') !== 'tab');
    return [...pills, ...rest].map(b => {
      const attr = ATTRS.find(a => b.hasAttribute(a));
      if (!attr) return null;
      const val = b.getAttribute(attr);
      const on = b.getAttribute('aria-selected') === 'true';
      const label = (on ? '✓ ' : '') + (b.textContent || '').replace(/\s+/g, ' ').trim();
      const run = () => {
        const fresh = this.element && [...this.element.querySelectorAll(`[data-ec-menu-nav] [${attr}]`)].find(x => x.getAttribute(attr) === val);
        if (fresh) fresh.click();
      };
      return { label, run };
    }).filter(Boolean);
  }
  _syncExtrasMenu() {
    const sb = window.StatusBanner && StatusBanner.instance;
    if (!sb || !sb.setPageItems) return;
    const screen = window.app && window.app.navigation && window.app.navigation.currentState;
    if (!this._extrasInMenu() || !this.element) { sb.setPageItems(screen, []); return; }
    const nav = this._menuNavItems();
    const items = [...this.element.querySelectorAll('[data-gc-extra]')].map(el => {
      const key = el.getAttribute('data-gc-extra');
      // The panel's own name (Panel label), else its heading — headings
      // before buttons, so a 💬 64 send button never names it.
      const h = ['summary', 'h2', 'h3', '.ec-h', 'button'].map(q => el.querySelector(q)).find(Boolean);
      let label = (el.getAttribute('data-menu-label') || (h || el).textContent || '').replace(/\s+/g, ' ').trim();
      if (label.length > 60) label = label.slice(0, 57) + '…';
      return label ? { label, run: () => this._showExtra(key) } : null;
    }).filter(Boolean);
    sb.setPageItems(screen, [...nav, ...this.menuOwnItems(), ...items]);
  }
  // A kind's own ☰ actions, after the pills / chips and before the panels
  // ({ label, run }).  The base: 📝 Text view where the screen has one.
  _hasTextView() { return false; }
  _textViewOn() { return this._hasTextView() && this.viewer.eventTextView; }
  menuOwnItems() {
    if (!this._hasTextView() || !this.viewer.eventTextViewToggle) return [];
    const on = this.viewer.eventTextView;
    const label = (window.MessageCopy && MessageCopy.block('event_center', 'menu_text_view')) || '📝 Text view';
    return [{ label: `${on ? '✓ ' : ''}${label}`, run: () => { Viewer.setTextView(!on); this._render(); } }];
  }
  _showExtra(key) {
    this._extraOpen = key;
    if (!this.element) return;
    let shown = null;
    this.element.querySelectorAll('[data-gc-extra]').forEach(el => {
      const on = el.getAttribute('data-gc-extra') === key;
      el.style.display = on ? 'block' : 'none';
      if (on) shown = el;
    });
    if (!shown) return;
    shown.querySelectorAll('details').forEach(d => { if (!d.open) d.open = true; });
    shown.scrollIntoView({ behavior: 'smooth', block: 'start' });
  }
  // Your GOING / NOT GOING sits ON the graphic for a player (owner 11/18
  // "going or not going button should be on graphic! … graphic is the
  // focus"), above it for staff.  Same markup + data-gc-my-avail either way.
  _availOnGraphic() { return !!(this.ev && window.Viewer && Viewer.account().eventAvailOnGraphic); }
  _myAvailBlockHtml() { return `<div data-gc-my-avail>${this._myAvailabilityHtml()}</div>`; }

  // 📇 CONTACT on the graphic of every event, games included (owner 11/20
  // "there should be a contact pill on all games and events" … "on the
  // grapic").  Staff only (viewer.canContact).  A tap opens the groups
  // under it — Everyone / Going / No response / Not going / Coaches — each
  // with the same 💬 / ✉ group composer the 👥 sections use
  // (_groupContactHtml → BulkMessageComposer, opening on the event's line).
  _contactGroups() {
    const ev = this.ev || {};
    const inactive = Array.isArray(ev.inactive) ? ev.inactive : [];
    const inactiveIds = new Set(inactive.map(r => r.person_id));
    const rsvps = (Array.isArray(ev.rsvps) ? ev.rsvps : [])
      .filter(r => r && (r.is_coach || r.response === 'yes' || !inactiveIds.has(r.person_id)));
    const players = rsvps.filter(r => !r.is_coach);
    const L = (tier, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier)) || fb;
    return [
      ['contact:all', L('group_all', '👥 Everyone'), players.concat(inactive)],
      ['contact:going', L('sec_going', '✓ Going'), players.filter(r => r.response === 'yes')],
      ['contact:noresp', L('sec_noresp', '– No response'),
        players.filter(r => r.response !== 'yes' && r.response !== 'no' && !r.injury && !r.suspension && !EventScreen.notChasing(r))],
      ['contact:notgoing', L('sec_notgoing', '✗ Not going'), players.filter(r => r.response === 'no')],
      ['contact:coaches', L('sec_coaches', '🧑‍🏫 Coaches'), rsvps.filter(r => r.is_coach)],
    ];
  }
  _contactPillHtml() {
    if (!this.ev || !this.viewer.canContact()) return '';
    const word = (window.MessageCopy && MessageCopy.block('contact_popup', 'button')) || 'CONTACT';
    const open = !!this._contactOpen;
    const rows = open ? this._contactGroups().map(([key, label, list]) => {
      const h = this._groupContactHtml(key, label, list);
      return h ? `<div style="font-size:0.74rem; font-weight:800; margin:6px 0 2px;">${this.escapeHtml(label)}</div>${h}` : '';
    }).join('') + this._rollCallHtml() : '';
    return `<div style="width:100%; margin:2px 0 8px; display:flex; flex-direction:column; align-items:center;">
        <button type="button" data-ec-contact-pill aria-expanded="${open}"
                style="padding:6px 16px; border-radius:999px; font-weight:800; font-size:13px; cursor:pointer;
                       border:2px solid #f5d442; color:${open ? '#0033a0' : '#fff'}; background:${open ? '#f5d442' : 'transparent'};">📇 ${this.escapeHtml(word)}</button>
        ${rows ? `<div style="max-width:100%; text-align:left; margin-top:6px; padding:4px 10px 6px;
                              border-radius:8px; background:rgba(0,0,0,0.25);">${rows}</div>` : ''}
      </div>`;
  }

  // 📣 Roll call under 📇 CONTACT (owner 11/30 "what happended to the role
  // caall into gm featuer. should be in contact for the event right?" ·
  // "for men at least since they use gm").  It lived only on the #rsvps
  // board and was left behind when the event page took over.  Where the
  // event's section has it on (teams[].roll_call — club_sections
  // .rsvp_roll_call, mig 543): the whole Going / Not going / still-to-answer
  // card as one text, a GroupMe post (teams[].roll_call_groupme — a section
  // with a chat, the Men) or a copy.  Same POST /api/rsvp-board/roll-call;
  // words = message_templates rsvp_roll_call.
  _rollCallScope() {
    const ev = this.ev || {};
    const teams = (Array.isArray(ev.teams) ? ev.teams : []).filter(t => t && t.roll_call && t.section);
    if (!teams.length || !this.eventId()) return null;
    const section = String(teams[0].section).toLowerCase();   // Mens → mens (RsvpBoard section keys)
    const mine = teams.filter(t => String(t.section).toLowerCase() === section);
    return { section, teamIds: mine.map(t => Number(t.id)).filter(Boolean), groupme: mine.some(t => t.roll_call_groupme) };
  }
  _rollCallHtml() {
    const sc = this._rollCallScope();
    if (!sc) return '';
    const c = (tier, fb) => (window.MessageCopy && MessageCopy.block('rsvp_roll_call', tier)) || fb;
    const b = (ch, label, bg) => `<button type="button" class="ec-send" data-ec-rollcall="${ch}"
        style="background:${bg}; padding:3px 10px; font-size:0.74rem;">${this.escapeHtml(label)}</button>`;
    const rc = this._rollCall && this._rollCall.eventId === this.eventId() ? this._rollCall : null;
    return `<div style="font-size:0.74rem; font-weight:800; margin:8px 0 2px;">${this.escapeHtml(c('page_title', 'Roll call'))}</div>
      <div style="display:flex; gap:6px; align-items:center; flex-wrap:wrap; margin:0 0 6px;">
        ${sc.groupme ? b('groupme', c('btn_groupme', '📣 ROLL CALL → GROUPME'), '#0f766e') : ''}
        ${b('sms', c('btn_sms', '📣 ROLL CALL TEXT'), '#b45309')}
        ${b('copy', c('btn_copy', '📋 COPY ROLL CALL'), '#475569')}
      </div>
      ${rc ? `<div style="font-size:0.74rem; margin:0 0 4px;">${rc.html}</div>
              ${rc.body ? `<pre style="white-space:pre-wrap; font:inherit; font-size:0.74rem; opacity:0.85; margin:0 0 6px; padding:6px 8px; border:1px solid rgba(255,255,255,0.25); border-radius:6px; max-width:420px;">${this.escapeHtml(rc.body)}</pre>` : ''}` : ''}`;
  }
  async _onRollCall(btn) {
    const sc = this._rollCallScope();
    if (!sc || btn.disabled) return;
    const channel = btn.dataset.ecRollcall;
    const c = (tier, tokens, fb) => (window.MessageCopy && MessageCopy.block('rsvp_roll_call', tier, tokens)) || fb;
    const eventId = this.eventId();
    btn.disabled = true; btn.textContent = '⏳';
    try {
      const res = await this.auth.fetch('/api/rsvp-board/roll-call', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ section: sc.section, fh_event_id: Number(eventId), team_ids: sc.teamIds, channel }),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
      let html;
      if (channel === 'sms') {
        const chunks = Screen.chunkContacts(data.contacts || [], data.kids, 10);   // parents of one kid never split (mig 682)
        const hrefs = chunks.map(ch => this.buildSmsComposeHref({ to: ch.join(','), body: data.body }));
        html = chunks.length <= 1
          ? this.escapeHtml(c('done_sms', { n: (data.contacts || []).length }, 'Roll call text drafted.'))
          : hrefs.map((h, i) => `<a class="ec-send" style="background:#b45309; padding:3px 10px; display:inline-block; margin:2px;" href="${this.escapeHtml(h)}">📣 ${i + 1}/${chunks.length} (${chunks[i].length})</a>`).join(' ');
        if (chunks.length === 1) (window.DesktopSms ? DesktopSms.open(hrefs[0]) : (window.location.href = hrefs[0]));
      } else if (channel === 'groupme') {
        html = this.escapeHtml(c('done_groupme', {}, 'Roll call posted to GroupMe.'));
      } else {
        try { await navigator.clipboard.writeText(data.body); } catch (_e) { /* the preview is selectable */ }
        html = this.escapeHtml(c('done_copy', {}, 'Roll call copied.'));
      }
      this._rollCall = { eventId, html, body: data.body || '' };
    } catch (err) {
      console.warn('[event] roll call failed:', err);
      this._rollCall = { eventId, html: `<span style="color:#fca5a5;">${this.escapeHtml(err.message)}</span>`, body: '' };
    }
    this._render();
  }

  // Who answered what, for a graphic's lists (the same cut as the 👥
  // sections: coaches, suspended, inactive and injured out).
  // Players marked Present or Late who did not say Going (No response /
  // Not going) — the event card puts them on the pitch, tagged.
  _cardCame() {
    if (!this.att || !this.att.roster) return [];
    const out = this._rsvpOutLists();
    return out.noResponse.concat(out.notChasing, out.notGoing).filter(r => {
      const st = (this.att.roster.get(Number(r.person_id)) || this.att.roster.get(r.person_id) || {}).status;
      return st === 'present' || st === 'late';
    });
  }

  // A 🪑 Reserve who said Not going is ✗ Not going like a Regular (owner
  // 11/19 "they should be in reserve cat if they didn't respond"); only the
  // unanswered stay 🪑 Reserves.  (A Going Reserve is in ev.rsvps already.)
  _reservesSaidNo() {
    return (Array.isArray(this.ev && this.ev.inactive) ? this.ev.inactive : []).filter(r => r && r.standby && r.response === 'no');
  }

  // 👪 "(Laura Foster)" after a kid's name — the server sends parents only
  // to the event's coaches and admins (mig 5418; owner 12/06 "for coach
  // view … so i see who is whose parents").
  _parentsHtml(r) {
    return r && r.parents ? ` <span style="font-weight:400; opacity:0.7;">(${this.escapeHtml(r.parents)})</span>` : '';
  }

  _rsvpOutLists() {
    const inactiveIds = new Set((Array.isArray(this.ev && this.ev.inactive) ? this.ev.inactive : []).map(r => r.person_id));
    const players = (Array.isArray(this.ev && this.ev.rsvps) ? this.ev.rsvps : [])
      .filter(r => r && !r.is_coach && !r.suspension && (r.response === 'yes' || !inactiveIds.has(r.person_id)));
    const unanswered = players.filter(r => r.response !== 'yes' && r.response !== 'no' && !r.injury);
    return {
      // 👋 never answered anything (mig 1520) → Not chasing, not No response
      noResponse: unanswered.filter(r => !EventScreen.notChasing(r)),
      notChasing: unanswered.filter(r => EventScreen.notChasing(r)),
      notGoing:   players.filter(r => r.response === 'no').concat(this._reservesSaidNo()),
      // 🩹 / ⛔ for the graphic (owner 11/19 "i should see all mens members"):
      // an open injury with no answer of his own; suspended for this game.
      injured:    players.filter(r => r.response !== 'yes' && r.response !== 'no' && r.injury),
      suspended:  (Array.isArray(this.ev && this.ev.rsvps) ? this.ev.rsvps : []).filter(r => r && !r.is_coach && r.suspension),
    };
  }

  // A pill was tapped — fetch what it shows the first time.
  onPill(key) {
    if (key === 'players' && this._canInvite() && !this.invites) this._loadInvites();
  }

  // The event is in hand — the kind's own first loads.  A game opened here
  // (the #my staff door) still gets its ✉️ draft buttons.
  onEventLoaded() {
    if (this.ev.kind === 'match' && this.ev.match_id != null) this._loadGameDrafts();
  }

  // A click the base did not handle (the target finder, the event).
  onClick(_t, _e) { return false; }

  // Carpool on practices and pickup (owner 2026-10-19); a game mounts its own.
  hasCarpool() { return !!this.ev && (this.ev.kind === 'practice' || this.ev.kind === 'pickup'); }

  // A player card's middle row, left of attendance (a practice's group
  // swatches), and the strip over the Going cards (its groups in play).
  _cardSideHtml(_r) { return '<span></span>'; }
  _goingTopHtml(_going) { return ''; }
  // A game splits Going by its lineup (mig 1284): { unplaced: [rsvp rows],
  // groups: [{ key, label, list }] } — unplaced open at the very top,
  // groups folded.  null = one Going section (practice, everyone-plays).
  _goingSplit(_going) { return null; }
  // Roll the list up (mig 1284; owner 11/11: "no matter what tab/pill in
  // event center is clicked we need roll up"): every section on every
  // pill a fold, closed until the coach opens it, so the page is a short
  // list of counts.  Every kind, every pill.
  _rollUp() { return true; }

  // Folds the owner wants open on arrival ("i will tell you what needs
  // standing expansion") — fold keys; empty = everything starts closed.
  static STANDING_OPEN = new Set([]);
  // 👋 Not chasing (mig 1520): a player who has never answered an RSVP
  // (needs_onboard from the event payload), not here on a call-up.
  static notChasing(r) { return !!(r && r.needs_onboard && !r.is_callup); }
  // 🪑 Regulars / Reserves (mig 1530) — men's events: a Reserve row rides in
  // ev.inactive with standby: true, or a men's team is tagged.
  _hasReserves() {
    const ev = this.ev || {};
    return (Array.isArray(ev.inactive) && ev.inactive.some(r => r && r.standby))
      || (Array.isArray(ev.teams) && ev.teams.some(t => t && t.section === 'Mens'));
  }
  // Is fold <key> open now: the coach's own toggle wins (kept across the
  // 15s refresh), else the standing list.
  foldOpen(key) { return this.folds.has(key) ? !!this.folds.get(key) : true; }   // nothing hidden by default (11/19)

  // A boxed panel (a game's details, contacts, roster sheet, a practice's
  // groups / plan …) as a fold: the summary is the panel's title, the
  // body everything under it.  Same open/closed memory as the card folds.
  panelFoldHtml(key, title, body, { aside = '' } = {}) {
    EventScreen.ensureCardStyles();
    if (!body && !title) return '';
    return `<details class="ev-panel" data-ec-fold="${key}" ${this.foldOpen(key) ? 'open' : ''}>
        <summary>${title}${aside ? ` <span style="font-weight:600; opacity:0.75;">· ${aside}</span>` : ''}</summary>
        <div class="ev-panel-in">${body}</div>
      </details>`;
  }

  // Leaving the page stops the live refresh.
  onExit() { this._stopLivePoll(); }

  // ── Live refresh ────────────────────────────────────────────────────
  // Answers land from phones while a coach has the page open (as Game
  // Center's 15s poll): refetch the open event, repaint only when the
  // RSVPs actually changed, so nothing jumps under a thumb.
  _startLivePoll() {
    this._stopLivePoll();
    this._pollTimer = setInterval(() => this._pollLive(), 15000);
    this._pollOnShow = () => { if (!document.hidden) this._pollLive(); };
    document.addEventListener('visibilitychange', this._pollOnShow);
  }

  _stopLivePoll() {
    if (this._pollTimer) { clearInterval(this._pollTimer); this._pollTimer = null; }
    if (this._pollOnShow) { document.removeEventListener('visibilitychange', this._pollOnShow); this._pollOnShow = null; }
  }

  async _pollLive() {
    if (document.hidden || !this.ev || this.pill !== 'players' || this._pollBusy) return;
    const id = this.ev.fh_event_id;
    this._pollBusy = true;
    try {
      const body = await this._json(`/api/calendar/events/${id}`);
      if (!this.ev || this.ev.fh_event_id !== id || !body.event) return;
      const key = (ev) => JSON.stringify((ev.rsvps || []).map(r => [r.person_id, r.response]));
      if (key(body.event) !== key(this.ev)) {
        this.ev = body.event;
        this._render();
        // A late yes / no re-runs the job fill — show the new holders.
        if (this.jobs) this._loadJobs();
        this._loadStanding();
      }
      // The phone's report on a reminder still on its way (or a link not
      // opened yet) arrives on the same beat.
      if (this.reminders) {
        const before = JSON.stringify(this.reminders);
        const data = await this._json(`/api/rsvp-board/reminders?fh_event_id=${id}`);
        if (this.ev && this.ev.fh_event_id === id && JSON.stringify(data.reminders || {}) !== before) {
          this.reminders = data.reminders || {};
          this._render();
        }
      }
    } catch (_err) {
      // A missed beat is fine; the next one tries again.
    } finally {
      this._pollBusy = false;
    }
  }

  // Club admins answer for a player (owner: Game Center's coach override,
  // now on practices) — the same POST/DELETE /api/calendar/rsvp a player
  // uses, with person_id; the row records who answered.  Tapping the lit
  // answer clears it.  Your own card answers as you (no person_id — the
  // same self write #my makes, so its eligibility rules apply).
  async _setRsvp(personId, response, active) {
    const key = `rsvp:${personId}`;
    if (this.saving.has(key)) return;
    this.saving.add(key);
    delete this.rsvpNote[personId];
    this._render();
    const id = this.ev.fh_event_id;
    const self = !!(this.att && this.att.me && this.att.me === personId);   // a child goes with person_id (guardian write)
    const target = self ? {} : { person_id: personId };
    try {
      if (active) {
        await this._json('/api/calendar/rsvp', { method: 'DELETE', body: JSON.stringify({ fh_event_id: id, ...target }) });
      } else {
        const body = await this._json('/api/calendar/rsvp', { method: 'POST', body: JSON.stringify({ fh_event_id: id, ...target, response }) });
        if (self && body && body.sms_opt_in && window.SmsOptInAsk) SmsOptInAsk.show(body.sms_opt_in);   // 📲 mig 647
        if (self && body && body.reg_ask && window.RegAsk) RegAsk.show(body.reg_ask);                   // 📝 mig 725
      }
      const row = (this.ev.rsvps || []).find(r => r.person_id === personId);
      if (row) row.response = active ? null : response;
    } catch (err) {
      this.rsvpNote[personId] = err.message;
    } finally {
      this.saving.delete(key);
    }
    this._render();
    if (this.ev && this.ev.fh_event_id === id) this._loadEvent(id);
  }

  render() {
    const div = document.createElement('div');
    div.className = 'screen';
    div.innerHTML = `
      <style>
        .ec-chip { padding:5px 12px; border-radius:999px; cursor:pointer; font-weight:600; font-size:0.8rem;
                   border:1px solid var(--border-color); background:var(--bg-secondary); color:var(--text-primary); }
        .ec-chip.on { background:var(--primary-color); color:#fff; border-color:transparent; }
        .ec-h { font-size:0.72rem; font-weight:800; letter-spacing:0.04em; text-transform:uppercase; opacity:0.75; }
        .ec-row { display:flex; align-items:center; justify-content:space-between; gap:8px; padding:4px 0;
                  border-bottom:1px solid var(--border-color); font-size:0.9rem; }
        .ec-att { width:26px; height:26px; padding:0; border-radius:50%; line-height:1; font-size:0.75rem; font-weight:800; cursor:pointer; }
        .ec-att[disabled] { opacity:0.5; cursor:wait; }
        .ec-badge { display:inline-flex; align-items:center; justify-content:center; width:22px; height:22px;
                    border-radius:50%; color:#fff; font-size:0.7rem; font-weight:800; }
        .ec-send { font-size:0.8rem; font-weight:700; color:#0f172a; padding:4px 9px; border-radius:999px; border:none; cursor:pointer; }
        .ec-send[disabled] { opacity:0.5; }
        .ec-box { border:1px solid var(--border-color); border-radius:10px; background:var(--bg-secondary); padding:12px; margin-bottom:var(--space-3); }
      </style>
      <div id="ec-body" style="padding: var(--space-4); max-width: 900px; margin: 0 auto;"></div>
    `;
    this.element = div;
    this._wire();
    return div;
  }

  onEnter(params = {}) {
    this.ev = params.event || null;
    this.loadingId = (!this.ev && params.fhEventId) ? Number(params.fhEventId) : null;
    this.pill = params.pill || 'players';   // render() falls back when the kind has no such pill
    this.att = null;
    this.seeAs = null;        // 👀 See as: 'player' | 'coach' | null — per open event
    this.invites = null;
    this.reminders = null;    // person_id → {sms, email, total} — who was reminded this week (mig 739)
    this.remindNote = {};     // person_id → last send error, shown on their row
    this.groupNote = '';      // the 📣 bar's result line (html)
    this.coachGroupNote = '';
    this.oppContacts = null;  // this game's 📇 people, for its ✉️ drafts
    this.jobs = null;         // 🧹 /api/jobs/event body (staff only; mig 978) — null until loaded / when refused
    this._panelDrafts = [];
    this.error = null;
    this.rsvpNote = {};
    this.remindOk = {};
    this.saving.clear();
    this.sessionPanel.reset();
    this.resetKind();
    this._render();
    // The DB copy (pill titles, the contact sheet's wording) — cached
    // across screens; repaint once it lands.
    if (window.MessageCopy) MessageCopy.load(this.auth).then(() => this._render()).catch(() => {});
    // The section's registration / docs forms for the 📇 Contact popup.
    if (window.SectionContact) SectionContact.load(this.auth).then(() => this._render()).catch(() => {});
    const loadAll = () => {
      if (!this.ev) return;
      this._loadAttendance();
      if (this.hasCarpool()) this.carpoolPanel.load().then(() => this._render());
      this._loadReminders();
      this._loadRelay();
      this._loadTextMarks().then(() => this._render());
      this._loadJobs();
      this._loadStanding();
      this.onEventLoaded();
    };
    if (this.ev) { loadAll(); this.syncHash(); }
    else if (this.loadingId) this._loadEvent(this.loadingId).then(loadAll);
    this._startLivePoll();
    // Pull Google Calendar in the background (GcalRefresh, 11/3): the event
    // shows from the DB now and repaints only if the pull moved or renamed it.
    if (window.GcalRefresh) GcalRefresh.ping(this.auth, () => this._refreshFromGcal());
  }

  async _refreshFromGcal() {
    if (!this.ev || !this.ev.fh_event_id) return;
    const id = this.ev.fh_event_id;
    const body = await this._json(`/api/calendar/events/${id}`);
    if (!body.event || !this.ev || this.ev.fh_event_id !== id) return;
    const key = (e) => JSON.stringify([e.title, e.starts_at, e.ends_at, e.location, e.description, e.kind]);
    if (key(body.event) === key(this.ev)) return;
    this.ev = body.event;
    this._render();
  }

  // Per-visit state a child keeps (cleared on every enter).
  resetKind() {}

  // #event/<fh_event_id>/<pill> — one URL shape for every kind
  // (EventKindSwitch.hash).  Game Center lights its own pill set.
  syncHash() { EventKindSwitch.syncHash(this.navigation, this.ev, this.pill); }

  // ── data ────────────────────────────────────────────────────────────
  // Admin "View as" (auth.viewAsPersonId): the event loads as that person,
  // but writes would run as the admin — so every write here is refused
  // with this line (event_center view_as_read_only, mig 1373).  '' = free.
  _viewAsReadOnly() {
    const va = this.auth && this.auth.getViewAs && this.auth.getViewAs();
    if (!va) return '';
    const name = va.personName || 'them';
    return (window.MessageCopy && MessageCopy.has && MessageCopy.has('event_center', 'view_as_read_only'))
      ? MessageCopy.block('event_center', 'view_as_read_only', { name })
      : `👀 View as is read-only — stop viewing as ${name} to change anything here.`;
  }

  // A failed save: the View-as refusal as a short note on the page (never
  // a browser alert — it blocks the page), anything else as before.
  _saveFailed(err, text) {
    if (err && err.viewAs) { this._flash(err.message); return; }
    alert(text);
  }

  _flash(text) {
    this.cpError = text;
    this._render();
    clearTimeout(this._flashTimer);
    this._flashTimer = setTimeout(() => { this.cpError = null; this._render(); }, 4000);
  }

  async _json(url, options = {}) {
    const method = (options.method || 'GET').toUpperCase();
    const ro = method !== 'GET' && this._viewAsReadOnly();
    if (ro) { const e = new Error(ro); e.viewAs = true; throw e; }
    const headers = { ...(options.headers || {}) };
    if (method !== 'GET') headers['Content-Type'] = 'application/json';
    const res = await this.auth.fetch(url, { ...options, headers });
    let body = null;
    try { body = await res.json(); } catch {}
    if (!res.ok) throw new Error((body && (body.message || body.error)) || `HTTP ${res.status}`);
    return body || {};
  }

  // One event by id — the door for { fhEventId }, and the refresh after an
  // invite moves the RSVP list (the picker feed only spans three weeks).
  async _loadEvent(id) {
    try {
      const body = await this._json(`/api/calendar/events/${id}`);
      if (this.ev ? this.ev.fh_event_id === id : this.loadingId === id) { this.ev = body.event; this.syncHash(); }
    } catch (err) {
      console.error('[event] event load failed:', err);
      if (!this.ev) this.error = 'Could not load that event.';
    }
    this.loadingId = null;
    this._render();
  }

  // 👻 Last RSVP + dues standing on every card (PersonStanding, 11/3).
  _loadStanding() {
    if (!window.PersonStanding || !this.ev) return;
    const ids = (this.ev.rsvps || []).map(r => r.person_id);
    PersonStanding.load(this.auth, ids).then(() => this._render()).catch(() => {});
  }

  // 🧹 This event's jobs and who holds them — the #jobs board's own call,
  // which runs the auto-fill first.  Club admins and coaches only (the API
  // answers 403 otherwise); a refusal just leaves the section out.
  async _loadJobs() {
    if (!this.ev) return;
    const id = this.ev.fh_event_id;
    try {
      const body = await this._json(`/api/jobs/event/${id}`);
      if (this.ev && this.ev.fh_event_id === id) { this.jobs = body; this._render(); }
    } catch (_err) {
      if (this.ev && this.ev.fh_event_id === id) this.jobs = null;
    }
  }

  // One card per job: holders by name, open spots, a switched-off job
  // dimmed.  Editing (assign, flag, toggle) stays on #jobs.
  _jobsHtml() {
    const jobs = this.jobs && Array.isArray(this.jobs.jobs) ? this.jobs.jobs : [];
    if (!jobs.length) return '';
    const cp = (tier, tokens, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens)) || fb;
    const esc = (t) => this.escapeHtml(t);
    const live = jobs.filter(j => !j.off);
    const needed = live.reduce((n, j) => n + (j.needed || 0), 0);
    const filled = live.reduce((n, j) => n + Math.min((j.assignments || []).length, j.needed || 0), 0);
    const cards = jobs.map(j => {
      const held = j.assignments || [];
      const open = j.off ? 0 : Math.max(0, (j.needed || 0) - held.length);
      const rows = held.map(a => `<div style="font-size:0.85rem;">${esc(a.name)}${a.not_done
          ? ` <span style="color:#f87171; font-size:0.72rem;">⚠ ${esc(cp('jobs_not_done', {}, 'not done'))}</span>` : ''}</div>`)
        .concat(Array.from({ length: open }, () =>
          `<div style="font-size:0.85rem; opacity:0.5; font-style:italic;">${esc(cp('jobs_open_slot', {}, 'Open'))}</div>`))
        .join('');
      return this.cardHtml({
        name: esc(j.title),
        right: j.off ? '' : `<span style="font-size:0.75rem; opacity:0.75;">${held.length}/${j.needed}</span>`,
        body: `<div style="font-size:0.72rem; opacity:0.7; margin:2px 0 4px;">${esc(j.description || '')}</div>`
            + (j.off ? `<div style="font-size:0.8rem; opacity:0.7;">${esc(cp('jobs_off', {}, 'Off for this event'))}</div>` : rows),
        attrs: j.off ? 'style="opacity:0.55;"' : '',
      });
    });
    const aside = `<span style="font-size:0.78rem;">${esc(cp('jobs_filled', { filled: String(filled), needed: String(needed) }, `${filled} of ${needed} filled`))}</span>`;
    const top = `<div style="text-align:right; margin:0 0 6px;"><button type="button" class="btn btn-secondary" data-ec-jobs
        style="padding:4px 12px; font-size:0.8rem;">${esc(cp('jobs_edit', {}, '✏️ Edit on Jobs board'))}</button></div>`;
    if (this._rollUp()) {
      return this.cardFoldHtml('data-ec-fold', 'jobs', this.folds.has('jobs') ? !!this.folds.get('jobs') : true, esc(cp('sec_jobs', {}, '🧹 Jobs')), jobs.length,
                               this.cardGridHtml(cards), { aside: esc(cp('jobs_filled', { filled: String(filled), needed: String(needed) }, `${filled} of ${needed} filled`)), top });
    }
    return this.cardSectionHtml(esc(cp('sec_jobs', {}, '🧹 Jobs')), jobs.length, this.cardGridHtml(cards), { aside, top });
  }

  // The people on this game's 📇 panel, then the drafts going to them.
  async _loadGameDrafts() {
    try {
      const res = await this.auth.fetch(`/api/opponents/for-match/${this.ev.match_id}`);
      this.oppContacts = res.ok ? await res.json() : null;
    } catch (err) {
      this.oppContacts = null;
    }
    await this._loadPanelDrafts();
    this._render();
  }

  // This game's drafts going to anyone in this panel (mig 728) — each is one
  // big ✉️ button: one click = Gmail with message + everyone.  A draft saved
  // without a game shows on any game of its people.
  async _loadPanelDrafts() {
    const o = this.oppContacts || {};
    const ids = [...(((o.club || {}).contacts) || []), ...(((o.league || {}).contacts) || [])].map(c => c.id);
    this._panelDrafts = [];
    if (!ids.length) return;
    try {
      const res = await this.auth.fetch(`/api/contact-drafts?contact_ids=${ids.join(',')}`);
      const data = await res.json().catch(() => ({}));
      const game = Number(this.matchId || (this.ev && this.ev.match_id));
      this._panelDrafts = (res.ok ? (data.drafts || []) : []).filter(d => !d.match_id || d.match_id === game);
    } catch (err) { this._panelDrafts = []; }
  }

  // attr: the click attribute of the screen drawing them.
  _panelDraftButtons(attr) {
    const esc = (t) => this.escapeHtml(t);
    return (this._panelDrafts || []).map(d => {
      const to = (d.recipients || []).map(r => r.name || r.email).join(', ');
      const note = window.MessageCopy ? MessageCopy.block('contact_draft', d.subject ? 'big_button_note' : 'big_button_note_text', { to }) : to;
      return `
        <div style="margin:4px 0 10px;">
          <button class="btn btn-primary" ${attr}="${d.id}" style="width:100%; padding:10px 14px; font-size:0.95rem; font-weight:700;">${d.subject ? '✉️' : '💬'} ${esc(d.label || d.subject || 'Email')}</button>
          <div style="font-size:0.66rem; opacity:0.7; margin-top:3px; line-height:1.35;">${esc(note)}</div>
        </div>`;
    }).join('');
  }

  // Gmail opens inside the click (no popup block).  The button stays: a click
  // can't tell whether it was sent (owner 2026-10-30).
  _panelDraftOpen(id) {
    const d = (this._panelDrafts || []).find(x => x.id === id);
    if (!d) return;
    if (!d.subject) { this._panelDraftText(d); return; }
    const to = (d.recipients || []).map(r => r.email).filter(Boolean).join(',');
    this.openGmailCompose(this.buildGmailComposeHref({ to, subject: d.subject, body: d.body }));
  }

  // A draft with no subject is a text (mig 916): the phones come from the
  // panel's contacts.
  _panelDraftText(d) {
    const o = this.oppContacts || {};
    const people = [...(((o.club || {}).contacts) || []), ...(((o.league || {}).contacts) || [])];
    const to = (d.recipients || []).map(r => (people.find(p => p.id === r.id) || {}).phone).filter(Boolean).join(',');
    const href = this.buildSmsComposeHref({ to, body: d.body });
    if (!href) return;
    if (window.DesktopSms) DesktopSms.open(href); else window.location.href = href;
  }

  // 📇 The other club's people through the one ContactPopup (owner
  // 2026-11-07: "event center contact to work same as players. open the
  // contact dialog with the standard messages").  MESSAGE = the opponent
  // templates (message_templates kind opponent, the tiers for-match sends),
  // filled with this game; the words stay editable.  A send still logs a
  // club_contact_messages row (POST /api/opponents/message) so "Last text /
  // email" keeps working.  Game Center's 📇 panel draws the same button.
  _oppContactButton(k, opts = {}) {
    if (!window.ContactPopup || !(k.phone || k.email)) return '';
    const o = this.oppContacts || {};
    const club = (o.club && o.club.name) || o.opponent_text || '';
    const me = (this.auth && this.auth.getUser && this.auth.getUser()) || {};
    const tokens = {
      club, contact_first: String(k.name || '').split(/\s+/)[0] || 'there',
      our_team: o.our_team || '', date: o.date || 'our next game', time: o.time || 'kick-off',
      venue: o.venue || 'the field', home_away: o.is_home === false ? 'at' : 'vs',
      sender: me.name || [me.first_name, me.last_name].filter(Boolean).join(' ') || '',
      message: '',
    };
    const matchId = Number(o.match_id || (this.ev && this.ev.match_id) || this.matchId || 0);
    const messages = (o.tiers || []).map(t => {
      const r = window.MessageCopy && MessageCopy.render('opponent', t.tier, tokens);
      if (!r) return null;
      return {
        key: t.tier, label: t.label, subject: r.subject || '', body: r.body || '', noClub: true,
        onSent: (_res, via, words) => {
          if (via === 'copy') return;
          this.auth.fetch('/api/opponents/message', { method: 'POST', body: JSON.stringify({
            contact_id: k.id, channel: via === 'email' ? 'email' : 'sms', tier: t.tier,
            match_id: matchId || undefined, message: t.tier === 'custom' ? (words || ' ') : '' }) }).catch(() => {});
          k.last_sent_at = 'just now'; k.last_channel = via === 'email' ? 'email' : 'sms';
        },
      };
    }).filter(Boolean);
    if (!messages.length) return '';
    return ContactPopup.button({
      key: `opp:${matchId}:${k.id}`, screen: this,
      recipients: [{ personId: null, name: k.name || k.role || club, phone: k.phone || null, email: k.email || null }],
      messages, defaultKey: messages.some(m => m.key === 'confirm') ? 'confirm' : messages[0].key,
      title: `Contact ${k.name || club}`, big: !!opts.big,
    });
  }

  // Event Center's 📇 block for a game: the other club's contacts, then the
  // league directors for this age group — one popup button each.  Only the
  // game's coaches get for-match (403 otherwise → nothing drawn).
  _oppContactsHtml() {
    const o = this.oppContacts;
    if (!o || !window.ContactPopup) return '';
    const esc = (t) => this.escapeHtml(t);
    const copy = (tier, tokens) => (window.MessageCopy && MessageCopy.block('opponent', tier, tokens)) || '';
    const row = (k) => `
      <div style="display:flex; align-items:center; gap:8px; padding:5px 0; border-top:1px solid var(--border-color); font-size:0.8rem;">
        <div style="flex:1; min-width:0;">
          <b>${esc(k.name || k.role || '')}</b>${k.name && k.role ? ` <span style="opacity:0.65;">· ${esc(k.role)}</span>` : ''}
          ${k.last_sent_at ? `<div style="font-size:0.66rem; opacity:0.6;">Last ${k.last_channel === 'sms' ? 'text' : 'email'} ${esc(k.last_sent_at)}</div>` : ''}
        </div>
        ${this._oppContactButton(k)}
      </div>`;
    const club = o.club, lg = o.league;
    const clubRows = ((club && club.contacts) || []).filter(k => k.phone || k.email);
    const lgRows = ((lg && lg.contacts) || []).filter(k => k.phone || k.email);
    if (!club && !lgRows.length) return '';
    const clubName = (club && club.name) || o.opponent_text || '';
    return `
      <div style="margin:0 0 var(--space-2); border:1px solid var(--border-color); border-radius:12px; padding:8px 12px;">
        <div style="font-size:0.75rem; font-weight:700; opacity:0.85; margin-bottom:2px;">${esc(copy('game_center_title', { club: clubName }) || `📇 Contact ${clubName}`)}</div>
        ${clubRows.map(row).join('') || `<div style="font-size:0.72rem; opacity:0.7;">${esc(club ? (copy('no_contacts') || 'No contact yet.') : (copy('game_center_none', { opponent: o.opponent_text || '?' }) || ''))}</div>`}
        ${lgRows.length ? `<div style="font-size:0.72rem; font-weight:700; opacity:0.8; margin-top:8px;">${esc(copy('game_center_league', { league: lg.name || lg.label }) || `🏛 ${lg.name || lg.label}`)}</div>${lgRows.map(row).join('')}` : ''}
      </div>`;
  }

  // Who was already reminded this week, per channel (GET /api/rsvp-board/
  // reminders, admins only — anyone else just gets no sent notes).
  async _loadReminders() {
    const id = this.eventId();
    if (!id) return;
    try {
      const data = await this._json(`/api/rsvp-board/reminders?fh_event_id=${id}`);
      this.reminders = data.reminders || {};
    } catch (_err) {
      this.reminders = null;
    }
    this._render();
  }

  // FH Texter (mig 667/673) — admins only; anyone else (403) just opens
  // their own texting app.
  async _loadRelay() {
    try {
      const st = await this._json('/api/phone-relay/status');
      this.relay = { device: (st.devices || [])[0] || null, today: st.today || 0, cap: st.cap || 0 };
    } catch (_err) {
      this.relay = null;
    }
    this._render();
  }

  // A 💬 reminder goes from the owner's phone when FH Texter can take it
  // (paired, online, under the day's cap) — Game Center's rule for an RSVP
  // reminder (_textRoute; never the club number, which is for opted-in game
  // links).  Otherwise the texting app opens with the message.
  _relayUsable() {
    const r = this.relay;
    return !!(r && r.device && r.device.online && r.today < r.cap);
  }

  // 📣 One group message to every player still unanswered on this event —
  // the group reminder Game Center's bar sends, named for this event.
  // The Coaches section has its own bar: same send, role 'coach'.
  // Carriers cap a group text around 10, so a bigger group is split into
  // parts (parents of one kid never share a part, mig 682).
  async _remindAll(btn) {
    const channel = btn.dataset.ecRemindAll === 'email' ? 'email' : 'sms';
    const role = btn.dataset.ecRemindRole === 'coach' ? 'coach' : 'player';
    const setNote = (html) => { if (role === 'coach') this.coachGroupNote = html; else this.groupNote = html; };
    const original = btn.textContent;
    btn.disabled = true;
    btn.textContent = '⏳';
    try {
      const data = await this._json('/api/rsvp-board/remind-event', {
        method: 'POST',
        body: JSON.stringify({ fh_event_id: this.ev.fh_event_id, scope: 'event', channel, role }),
      });
      const contacts = data.contacts || [];
      const skipped = data.no_contact
        ? ` · ${data.no_contact} skipped (no ${channel === 'sms' ? 'mobile' : 'email'} on file)` : '';
      if (channel === 'email') {
        this.openGmailCompose(this.buildGmailComposeHref({ bcc: contacts.join(','), subject: data.subject, body: data.body }));
        setNote(this.escapeHtml(`✉ Email drafted to ${contacts.length} (BCC)${skipped}`));
      } else {
        const CHUNK_SIZE = 10;
        const chunks = Screen.chunkContacts(contacts, data.kids, CHUNK_SIZE);
        const hrefs = chunks.map(c => this.buildSmsComposeHref({ to: c.join(','), body: data.body }));
        if (chunks.length === 1) {
          (window.DesktopSms ? DesktopSms.open(hrefs[0]) : (window.location.href = hrefs[0]));
          setNote(this.escapeHtml(`💬 Group text drafted to ${contacts.length}${skipped}`));
        } else {
          setNote(`Carriers cap a group text around ${CHUNK_SIZE} people — open each part: ` +
            hrefs.map((h, i) => `<a href="${this.escapeHtml(h)}" class="ec-send" style="background:#38bdf8; text-decoration:none;">💬 Part ${i + 1}/${chunks.length} (${chunks[i].length})</a>`).join(' ')
            + this.escapeHtml(skipped));
        }
      }
      await this._loadReminders();
    } catch (err) {
      setNote(`<span style="color:#f87171;">${this.escapeHtml(err.message)}</span>`);
      btn.textContent = original;
      btn.disabled = false;
      this._render();
    }
  }

  // "reminded Mon 6:40 PM ×2" — the newest send on either channel this week.
  _remindedNote(personId) {
    const r = this.reminders && this.reminders[String(personId)];
    if (!r) return '';
    const sends = [r.sms, r.email].filter(Boolean);
    if (!sends.length) return '';
    const latest = sends.reduce((a, b) => (String(a.sent_at) > String(b.sent_at) ? a : b));
    const count = sends.reduce((n, x) => n + (x.count || 0), 0);
    const d = new Date(latest.sent_at);
    const time = isNaN(d) ? '' : `${d.toLocaleDateString('en-US', { weekday: 'short' })} ${d.toLocaleTimeString('en-US', { hour: 'numeric', minute: '2-digit' })}`;
    const fill = (window.MessageCopy && MessageCopy.block('event_center', 'reminded', { time, count: count > 1 ? String(count) : '' }));
    return fill || `reminded ${time}${count > 1 ? ` ×${count}` : ''}`;
  }

  // What the phone reported back for the newest FH Texter reminder (owner
  // 2026-10-26: "can it send back success?"): queued → sent → delivered,
  // or failed with why, then when the link in it was first opened.
  _relayStatusHtml(personId) {
    const t = this.reminders && this.reminders[String(personId)] && this.reminders[String(personId)].relay;
    if (!t) return '';
    const when = (iso) => {
      const x = new Date(iso);
      return isNaN(x) ? '' : x.toLocaleTimeString('en-US', { hour: 'numeric', minute: '2-digit' });
    };
    const cp = (tier, tokens, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens)) || fb;
    const failed = t.status === 'failed';
    const text = failed ? cp('relay_failed', { error: t.error || '?' }, `📱 FAILED — ${t.error || '?'}`)
      : t.status === 'delivered' ? cp('relay_delivered', { time: when(t.at) }, `📱 delivered ${when(t.at)} ✓`)
      : t.status === 'sent' ? cp('relay_sent_at', { time: when(t.at) }, `📱 sent ${when(t.at)}, waiting for delivery…`)
      : cp('relay_queued', {}, '📱 queued on the phone…');
    const opened = t.opened_at ? ` · ${this.escapeHtml(cp('relay_opened', { time: when(t.opened_at) }, `opened ${when(t.opened_at)} 👀`))}` : '';
    return `<span style="font-weight:700; color:${failed ? '#ef4444' : t.status === 'delivered' ? '#22c55e' : '#fbbf24'};">${this.escapeHtml(text)}</span>${opened}`;
  }

  // The row's buttons: This one 💬 ✉ · All open 💬 ✉, then the sent note.
  // One ✉ CONTACT button per card (Game Center's, mig 654): the
  // primary-channel badge, the button that opens the sheet (WHAT / HOW /
  // whether each way works), and one status line — what was sent and how
  // it went.  noResp: they have not answered an event still open, so the
  // sheet leads with the RSVP reminder.
  // The one 📇 Contact popup (owner 2026-11-03: "contact popup is all
  // inclusive"): this event's RSVP reminder first when they owe an answer,
  // then the section's list (components/section-contact.js) — the same
  // list #teams offers for Men's / Women's / Boys / Girls.  Recipients are
  // the card's own contact rows (every parent of a kid, mig 682).
  // inactive: a 💤 Inactive card (mig 1217, owner 2026-11-10: "it should
  // have that as option just like active players") — he owes no answer, so
  // no reminder; his RSVP link is the 🎟 invite, preselected, for a game or
  // a practice.
  // The flags are the caller's old hints; what the person owes this event
  // is worked out once, here, from the event's own rows (_eventContactNeed)
  // — so a 🪑 Reserve or 👋 never-answered card gets its RSVP way in too.
  _contactButtonHtml(r, st, _noResp, _inactive = false) {
    if (!st) return '';
    const cfg = this._eventContactCfg(r.person_id);
    return cfg ? ContactPopup.button(cfg) : '';
  }

  // The event's row for a person: the RSVP list first, else the event's
  // inactive / 🪑 Reserve rows (not on the list).
  _eventPersonRow(pid) {
    const id = Number(pid);
    const find = (list) => (Array.isArray(list) ? list : []).find(x => x && Number(x.person_id) === id) || null;
    return this.ev ? (find(this.ev.rsvps) || find(this.ev.inactive)) : null;
  }

  // What a person owes this event, for 📇 Contact (owner 11/19: "if i click
  // a no response or reserves it sould allow me to contact to rsvp"):
  //   'remind' — on the list, no answer yet (– No response, a coach, a
  //              👋 never-answered Reserve), staff who may remind;
  //   'callup' — 🪑 Reserve / 💤 Inactive, not on the list: their RSVP link
  //              is the 🎟 invite (needs the invites load);
  //   'ask'    — a 🪑 Reserve who can already answer (no invite needed):
  //              the 📣 Ask Reserves message, just to him;
  //   null     — answered, injured, suspended, or the event is over.
  _eventContactNeed(pid) {
    const id = Number(pid);
    if (!id || !this.ev || this._isPast(this.ev)) return null;
    const off = (Array.isArray(this.ev.inactive) ? this.ev.inactive : []).find(x => x && Number(x.person_id) === id);
    if (off && off.response !== 'yes') {
      // 🪑 mig 1607 (owner 11/20 "if 'reminding' a reserve … say we are
      // calling them up"): a Reserve not yet asked gets the 🎟 Call-up —
      // sending it is the ask, and he moves to No response for this event.
      if (this._canInvite()) return 'callup';
      return off.standby ? 'ask' : null;
    }
    const r = (Array.isArray(this.ev.rsvps) ? this.ev.rsvps : []).find(x => x && Number(x.person_id) === id);
    if (!r || r.suspension || r.injury || r.response === 'yes' || r.response === 'no') return null;
    return this.viewer.canRemind() ? 'remind' : null;
  }

  // The one 📇 Contact popup (owner 2026-11-03: "contact popup is all
  // inclusive"): this event's RSVP way in first when they owe an answer
  // (the reminder, or the 🎟 invite preselected for a Reserve / Inactive —
  // mig 1217), then the section's list (components/section-contact.js) —
  // the same list #teams offers for Men's / Women's / Boys / Girls.
  // Recipients are the person's contact rows (every parent of a kid, mig 682).
  // Used by the card's button and the player sheet's 📇 Contact tab.
  _eventContactCfg(pid) {
    pid = Number(pid);
    const st = (this.textMarks && this.textMarks.people && this.textMarks.people[String(pid)]) || null;
    if (!window.ContactPopup || !window.SectionContact || !st || !pid) return null;
    const r = this._eventPersonRow(pid) || { person_id: pid };
    const rows = Array.isArray(st.recipients) && st.recipients.length ? st.recipients : [st];
    const recipients = rows
      .map(x => ({ personId: x.recipient_person_id || pid, name: x.recipient_name || r.name || '',
                   phone: x.phone || null, email: x.email || null, forPersonId: pid }))
      .filter(x => x.phone || x.email);
    // Never a person without a contact button (owner 11/11): no phone and
    // no email → the popup still opens, each route greyed with its reason
    // ("No email on file", "No mobile number on file") and 📋 Copy.
    if (!recipients.length) recipients.push({ personId: pid, name: r.name || '', phone: null, email: null, forPersonId: pid });
    const first = r.first_name || String(r.name || '').split(' ')[0] || '';
    const parentRow = recipients.find(x => x.personId !== pid);
    const need = this._eventContactNeed(pid);
    const remind = need === 'remind' ? [{
      // Sent from this event, so it leads with it: the words name it first
      // and the link opens the roll call on it (?e=…&more=1), highlighted,
      // with the rest they owe this week below (RsvpBoardController remind).
      key: 'remind', label: this._remindLabel(), noClub: true,
      resolve: async (rc, channel) => {
        const data = await this._postReminder('/api/rsvp-board/remind', {
          person_id: pid, channel, fh_event_id: this.eventId() || 0, recipient_person_ids: [rc.personId] });
        const x = (data.sends && data.sends[0]) || data;
        const href = channel === 'email' ? x.gmail_href : x.sms_href;
        if (!href) throw new Error('No message came back');
        return { ...x, href };
      },
      onSent: () => this._loadReminders().then(() => { this._render(); this._sheetRefresh(); }),
    }] : [];
    // 📣 Ask Reserves, one man (mig 1530 words: ask_standby_subject / _body).
    const evw = this.ev || {};
    const what = [EventLabels.title(evw), EventLabels.when(evw)].filter(Boolean).join(' · ');
    const where = EventLabels.homeSetup(evw) || evw.location || '';
    const askBody = need === 'ask' && window.MessageCopy ? MessageCopy.block('event_center', 'ask_standby_body', { event: what, where }) : '';
    const ask = askBody ? [{
      key: 'ask_reserve', label: (window.MessageCopy && MessageCopy.block('event_center', 'ask_reserve_msg')) || '📣 Ask (Reserve) — can you make it?',
      subject: (window.MessageCopy && MessageCopy.block('event_center', 'ask_standby_subject', { event: what })) || what,
      body: askBody,
    }] : [];
    const invite = need === 'callup' && this.ev && this.ev.fh_event_id ? [SectionContact.callupMessage(this, this.ev.fh_event_id, pid, {
      practice: this.ev.kind !== 'match',
      onSent: () => Promise.all([this._loadInvites(), this._loadEvent(this.ev.fh_event_id)]).then(() => this._sheetRefresh()),
    })] : [];
    return {
      key: `ec:${this.eventId()}:${pid}`, screen: this, recipients,
      messages: SectionContact.messages(this.ev && this.ev.category, {
        screen: this, playerId: pid, first,
        parentFirst: parentRow ? String(parentRow.name || '').split(' ')[0] : '',
        context: [...invite, ...ask, ...remind],
      }),
      ...(invite.length ? { defaultKey: 'callup' } : ask.length ? { defaultKey: 'ask_reserve' } : {}),
      flagged: !!need,
      title: `Contact ${r.name || first}`,
    };
  }

  _contactLineHtml(r, noResp, inactive = false) {
    const pid = r.person_id;
    const st = (this.textMarks && this.textMarks.people && this.textMarks.people[String(pid)]) || null;
    const cb = (tier, tokens) => (window.MessageCopy && MessageCopy.block('contact_box', tier, tokens)) || '';
    const hasPhone = st ? !!st.phone : true;
    const consent = st ? st.consent : 'none';
    const badge = !hasPhone ? cb('badge_nophone') : consent === 'in' ? cb('badge_in')
                : consent === 'stopped' ? cb('badge_stopped') : cb('badge_none');
    this._contactCtx = this._contactCtx || {};
    this._contactCtx[pid] = { name: r.name || [r.first_name, r.last_name].filter(Boolean).join(' ') || '', noResp, gap: null, st };
    const err = this.remindNote[pid];
    const relay = this._relayStatusHtml(pid);
    const ok = this.remindOk[pid];
    const reminded = this.escapeHtml(this._remindedNote(pid));
    const reply = st && st.reply_body ? this.escapeHtml(cb('reply', { time: this._sentWhen(st.reply_at), body: st.reply_body })) : '';
    const status = [
      err ? `<span style="color:#f87171;">${this.escapeHtml(err)}</span>`
        : relay || (ok ? `<span style="color:#22c55e; font-weight:700;">${this.escapeHtml(ok)}</span>` : ''),
      reminded,
      reply ? `<span style="color:#38bdf8; font-weight:700;">${reply}</span>` : '',
    ].filter(Boolean).join(' · ');
    return `
      <div data-gc-contact style="margin-top:6px;">
        <div style="display:flex; align-items:center; justify-content:space-between; gap:6px;">
          <span style="font-size:0.68rem; font-weight:800;">${this.escapeHtml(badge)}</span>
          ${this._contactButtonHtml(r, st, noResp, inactive)}
        </div>
        <div data-gc-squad-note style="font-size:0.66rem; opacity:0.85; min-height:1.3em; margin-top:3px; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">${status || '&nbsp;'}</div>
      </div>`;
  }

  async _loadAttendance() {
    const id = this.ev.fh_event_id;
    try {
      const body = await this._json(`/api/calendar/events/${id}/attendance`);
      if (!this.ev || this.ev.fh_event_id !== id) return;
      const viewer = Viewer.fromAttendance(body);
      this.att = { viewer,
                   me: Number(body.me_person_id) || 0,
                   roster: new Map((body.roster || []).map(r => [r.person_id, r])) };
      // 🎟 Invites sit under All Players — load them with it.
      if (this.pill === 'players' && this._canInvite() && !this.invites) this._loadInvites();
    } catch (err) {
      console.error('[event] attendance load failed:', err);
      this.att = { viewer: new PlayerViewer(), roster: new Map() };
    }
    this._render();
  }

  async _loadInvites() {
    const id = this.eventId();
    if (!id) { this.invites = null; return; }
    try {
      const body = await this._json(`/api/calendar/events/${id}/invites`);
      if (this.eventId() !== id) return;
      this.invites = { invites: body.invites || [], candidates: body.candidates || [], caps: body.caps || [], suspended: body.suspended || [] };
    } catch (err) {
      console.error('[event] invites load failed:', err);
      this.invites = { error: err.message || 'Could not load invites' };
    }
    this._render();
  }

  // Tap a status to set it; tap the active one to clear it.
  // ── The bottom sheet (was Game Center's swap sheet; on the base since 11/18 so
  // the practice card's player sheet shares it).  top = a row of coloured pills
  // above the grid (✅ attendance P/A/L/E).
  // The sheet itself: fixed to the bottom of the viewport, on
  // document.body so _render()'s repaint of this.element cannot wipe it.
  // A row runs its action, then the screen repaints and saves once; a
  // grid pill (the move sheet's positions) runs its own, which may open
  // the next sheet, so it repaints and saves itself.
  _openSwapSheet({ title, sub, gridLabel = '', grid = [], rows, topLabel = '', top = [] }) {
    this._closeSwapSheet();
    const esc = (t) => this.escapeHtml(t);
    const overlay = document.createElement('div');
    overlay.id = 'gc-swap-sheet';
    overlay.style.cssText = `position:fixed; inset:0; z-index:1000; background:rgba(0,0,0,0.55);
      display:flex; align-items:flex-end; justify-content:center;`;
    const rowStyle = (r) => `display:block; width:100%; text-align:left; padding:12px 16px; border:0;
      border-top:1px solid var(--border-color); background:transparent; color:var(--text-primary);
      font:inherit; font-weight:600; cursor:${r.disabled ? 'not-allowed' : 'pointer'}; opacity:${r.disabled ? '0.45' : '1'};`;
    overlay.innerHTML = `
      <div role="dialog" aria-modal="true" data-swap-dialog
        style="background:var(--bg-surface); color:var(--text-primary); width:100%; max-width:480px;
               border:1px solid var(--border-color); border-radius:14px 14px 0 0; max-height:85vh; overflow-y:auto;
               box-shadow:0 -10px 40px rgba(0,0,0,0.45); padding-bottom:env(safe-area-inset-bottom);">
        <div style="padding:14px 16px 10px;">
          <div style="font-weight:800; font-size:1rem;">${esc(title)}</div>
          ${sub ? `<div style="font-size:0.82rem; color:var(--text-muted); margin-top:3px;">${esc(sub)}</div>` : ''}
        </div>
        ${top.length ? `
          <div style="padding:0 16px 12px;">
            ${topLabel ? `<div style="font-size:0.7rem; letter-spacing:0.06em; text-transform:uppercase; color:var(--text-muted); margin-bottom:6px;">${esc(topLabel)}</div>` : ''}
            <div style="display:flex; flex-wrap:wrap; gap:6px;">
              ${top.map((g, i) => `
                <button type="button" data-swap-top="${i}" title="${esc(g.title || '')}"
                  style="flex:1 1 0; min-width:64px; height:44px; padding:0 10px; border-radius:6px; font:inherit; font-weight:800; font-size:0.9rem; cursor:pointer;
                         border:1px solid ${g.color}; background:${g.active ? g.color : 'transparent'}; color:${g.active ? '#fff' : g.color};">
                  ${esc(g.label)}
                </button>`).join('')}
            </div>
          </div>` : ''}
        ${grid.length ? `
          <div style="padding:0 16px 12px;">
            ${gridLabel ? `<div style="font-size:0.7rem; letter-spacing:0.06em; text-transform:uppercase; color:var(--text-muted); margin-bottom:6px;">${esc(gridLabel)}</div>` : ''}
            <div style="display:flex; flex-wrap:wrap; gap:6px;">
              ${grid.map((g, i) => `
                <button type="button" data-swap-pill="${i}" title="${esc(g.title || '')}"
                  style="min-width:44px; height:44px; padding:0 10px; border-radius:6px; font:inherit; font-weight:800; font-size:1rem; cursor:pointer;
                         ${g.active ? 'background:#22c55e; color:#052e16; border:1px solid #22c55e;'
                           : g.taken ? 'background:#1e293b; color:#64748b; border:1px solid #334155;'
                           : 'background:#334155; color:#fff; border:1px solid #475569;'}">
                  ${esc(g.label)}
                </button>`).join('')}
            </div>
          </div>` : ''}
        ${rows.map((r, i) => `
          <button type="button" data-swap-row="${i}" ${r.disabled ? 'disabled' : ''} style="${rowStyle(r)}">
            <div>${esc(r.label)}</div>
            ${r.note ? `<div style="font-size:0.76rem; font-weight:500; color:var(--text-muted); margin-top:2px;">${esc(r.note)}</div>` : ''}
          </button>`).join('')}
        <button type="button" data-swap-cancel style="${rowStyle({})} text-align:center; color:var(--text-muted);">
          ${esc((window.MessageCopy && MessageCopy.block('lineup_swap', 'cancel', {})) || '×')}
        </button>
      </div>`;
    // One listener on the overlay; the dialog must NOT stop propagation
    // or nothing in it is ever heard (the 2026-09-26 "cancel doesn't
    // even work" bug).
    overlay.addEventListener('click', (e) => {
      e.stopPropagation();
      const topBtn = e.target.closest('[data-swap-top]');
      if (topBtn) {
        const g = top[Number(topBtn.getAttribute('data-swap-top'))];
        this._closeSwapSheet();
        if (g) g.run();
        return;
      }
      const pill = e.target.closest('[data-swap-pill]');
      if (pill) {
        const g = grid[Number(pill.getAttribute('data-swap-pill'))];
        this._closeSwapSheet();
        if (g) g.run();
        return;
      }
      const row = e.target.closest('[data-swap-row]');
      if (row) {
        if (row.disabled) return;
        const r = rows[Number(row.getAttribute('data-swap-row'))];
        this._closeSwapSheet();
        // A row that opened another sheet or already repainted returns
        // false; the rest get one repaint + one debounced save here.
        if (r && r.run() !== false) { this._render(); if (this._scheduleSave) this._scheduleSave(); }
        return;
      }
      if (e.target.closest('[data-swap-cancel]') || !e.target.closest('[data-swap-dialog]')) {
        this._closeSwapSheet();   // Cancel row, or the dimmed backdrop
      }
    });
    this._swapSheetKey = (e) => { if (e.key === 'Escape') this._closeSwapSheet(); };
    document.addEventListener('keydown', this._swapSheetKey);
    document.body.appendChild(overlay);
  }

  _closeSwapSheet() {
    document.getElementById('gc-swap-sheet')?.remove();
    if (this._swapSheetKey) { document.removeEventListener('keydown', this._swapSheetKey); this._swapSheetKey = null; }
  }

  // A name on the event card, for staff (Viewer canMark): data hook + pointer.
  _cardTapAttr(r) {
    const pid = r && Number(r.person_id);
    if (!pid || !this.viewer.canMark()) return '';
    EventScreen.ensureCardStyles();   // [data-ec-tap-person] { cursor:pointer }
    return `data-ec-tap-person="${pid}" role="button" `;
  }
  // A person tapped on an event (the graphic, a ⋯ on a card, Game Center's
  // move sheet) → the ONE player sheet (owner 11/19: "when you click a player
  // it should bring up a consistent interface … player profile and have
  // contact button and then one of the options knows what event it spawned
  // from").  Same tabs as every screen; this event adds to two of them:
  //   📇 Contact — the normal Contact popup, this event's RSVP way in first
  //               (_eventContactCfg) and the line saying what they owe;
  //   ✅ the sheet's mini attendance starts on this event (eventId) — on
  //               every tab, so a – No response or ✗ Not going who showed up
  //               is one tap from his roll (owner 11/21); a mark made there
  //               comes back through onChange and repaints this page.
  // It opens on what matters now: Contact when they owe an answer, else Person.
  _openPersonSheet(personId, tab = null) {
    if (!window.PlayerSheet || !personId) return;
    const pid = Number(personId);
    const start = tab || (this._eventContactNeed(pid) && this.viewer.canContact() ? 'contact' : 'person');
    PlayerSheet.open({ host: this.element, auth: this.auth, tab: start, eventId: this.eventId() || 0,
      resolve: () => this._sheetPerson(pid), extras: () => this._sheetExtras(pid),
      onChange: (what, d) => { if (what === 'attendance') this._sheetAttendanceSaved(d); } });
    // A Reserve / Inactive's RSVP link is the 🎟 invite: the candidates load
    // once (the 👥 pill does the same), then the sheet redraws.
    if (this.ev && !this.invites && this._canInvite() && (this.ev.inactive || []).some(x => x && Number(x.person_id) === pid)) {
      this._loadInvites().then(() => this._sheetRefresh());
    }
  }

  // This event's parts of the player sheet (see _openPersonSheet).
  _sheetExtras(pid) {
    const cp = (tier, fb, tk = {}) => (window.MessageCopy && MessageCopy.block('event_center', tier, tk))
      || fb.replace(/\{(\w+)\}/g, (m, k) => (k in tk ? tk[k] : m));
    const esc = (t) => this.escapeHtml(String(t == null ? '' : t));
    const out = {};
    const what = this.ev ? EventLabels.title(this.ev) : '';
    const cfg = this.viewer.canContact() ? this._sheetContactCfg(pid) : null;
    if (cfg) {
      const need = this._eventContactNeed(pid);
      const note = need === 'remind' ? cp('sheet_contact_remind', "Hasn't answered {event} — 📣 RSVP reminder is first in Contact.", { event: what })
        : need === 'ask' ? cp('sheet_contact_ask', '🪑 Reserve for {event} — 📣 Ask (can you make it?) is first in Contact.', { event: what })
        : need === 'callup' ? cp('sheet_contact_callup', 'Not on the list for {event} — 🎟 RSVP link (invite) is first in Contact.', { event: what })
        : cp('sheet_contact_event', 'From {event}.', { event: what });
      out.contact = { flag: !!need, html: `<div style="font-size:0.82rem; margin:0 0 8px; color:${need ? '#f0abfc' : 'var(--text-muted)'};">${esc(note)}</div>
        <div style="display:flex;">${ContactPopup.button({ ...cfg, key: `${cfg.key}:sheet`, big: true })}</div>` };
    }
    return out;
  }
  // The sheet's 📇 config — Game Center swaps in its own for lineup players.
  _sheetContactCfg(pid) { return this._eventContactCfg(pid); }
  // The sheet's mini attendance saved a mark: this event's → the roll here
  // (boxes, tallies, who came without saying Going) follows it.
  _sheetAttendanceSaved(d) {
    if (!d || !this.att || Number(d.eventId) !== Number(this.eventId())) return;
    const pid = Number(d.personId);
    this.att.roster.set(pid, { ...(this.att.roster.get(pid) || { person_id: pid }), status: d.status || null });
    this._render();
  }
  _sheetRefresh() { if (window.PlayerSheet && PlayerSheet.isOpen && PlayerSheet.isOpen()) PlayerSheet.refresh(); }

  // ✅ Attendance pills for a player sheet (owner 11/18 "if we click a player
  // during start of practice or game it adds in attendance option"): from the
  // event's day on, for viewers who may mark, people on the attendance roster.
  // [] otherwise.  Tap = _markAttendance (tap the lit one to clear).
  _attendanceTop(personId) {
    if (!personId || !this.att || !this.viewer.canMark() || !this._eventDayReached()) return [];
    if (!this.att.roster.has(personId)) return [];
    const status = (this.att.roster.get(personId) || {}).status;
    return EventScreen.ATTENDANCE.map(s => ({
      label: s.label, color: s.color, active: status === s.id,
      title: status === s.id ? `${s.label} — tap to clear` : s.label,
      run: () => this._markAttendance(personId, s.id, status === s.id),
    }));
  }
  _attendanceTopLabel() { return (window.MessageCopy && MessageCopy.block('event_center', 'attendance_label')) || 'Attendance'; }

  async _markAttendance(personId, status, active) {
    const key = `att:${personId}`;
    const id = this.eventId();
    if (!this.att || !id || this.saving.has(key)) return;
    const prev = this.att.roster.get(personId) || null;
    this.saving.add(key);
    // Cleared = the row stays with no status (a game card shows P/A/L/E only
    // for people on the attendance roster — Game Center, same rule since 11/16).
    this.att.roster.set(personId, { ...(prev || { person_id: personId }), status: active ? null : status });
    this._render();
    this._sheetRefresh();
    try {
      await this._json(`/api/calendar/events/${id}/attendance`, {
        method: active ? 'DELETE' : 'POST',
        body: JSON.stringify(active ? { person_id: personId } : { person_id: personId, status }),
      });
    } catch (err) {
      console.error('[event] attendance save failed:', err);
      if (prev) this.att.roster.set(personId, prev); else this.att.roster.delete(personId);
      this._saveFailed(err, `Could not save attendance: ${err.message}`);
    } finally {
      this.saving.delete(key);
      this._render();
      this._sheetRefresh();
    }
  }

  // From the event's calendar day on (mark-all is for taking the roll, not
  // pre-filling next week).
  _eventDayReached() {
    const d = new Date(this.ev && this.ev.starts_at);
    if (isNaN(d)) return true;
    d.setHours(0, 0, 0, 0);
    return Date.now() >= d.getTime();
  }

  // ✓ Mark all present: the same POST per person as a P tap, four at a
  // time; a failed one goes back to unmarked and is named in the alert.
  async _markAllPresent(personIds) {
    if (!this.att || !personIds.length || this.saving.has('att:all')) return;
    if (this._viewAsReadOnly()) { this._flash(this._viewAsReadOnly()); return; }
    const id = this.ev.fh_event_id;
    this.saving.add('att:all');
    personIds.forEach(p => { this.saving.add(`att:${p}`); this.att.roster.set(p, { person_id: p, status: 'present' }); });
    this._render();
    const failed = [];
    const queue = personIds.slice();
    const worker = async () => {
      while (queue.length) {
        const p = queue.shift();
        try {
          await this._json(`/api/calendar/events/${id}/attendance`, {
            method: 'POST', body: JSON.stringify({ person_id: p, status: 'present' }),
          });
        } catch (err) {
          console.error('[event] mark-all save failed for', p, err);
          this.att.roster.delete(p);
          failed.push(p);
        } finally {
          this.saving.delete(`att:${p}`);
        }
      }
    };
    await Promise.all([worker(), worker(), worker(), worker()]);
    this.saving.delete('att:all');
    this._render();
    if (failed.length) alert(`Could not mark ${failed.length} present — tap P on them again.`);
  }

  async _revokeInvite(personId) {
    const key = `inv:${personId}`;
    if (this.saving.has(key)) return;
    this.saving.add(key);
    this._render();
    try {
      await this._json(`/api/calendar/events/${this.eventId()}/invites/${personId}`, { method: 'DELETE' });
    } catch (err) {
      console.error('[event] revoke failed:', err);
      this._saveFailed(err, `Could not withdraw invite: ${err.message}`);
    } finally {
      this.saving.delete(key);
    }
    await Promise.all([this._loadInvites(), this._loadEvent(this.eventId())]);
  }

  // ---- Contact sheet hooks (children override) ----
  // WHAT a card can send: the RSVP reminder when they have not answered,
  // and a blank text.  A game adds its game link, registration form and
  // dues note.
  contactWhats(c) {
    const whats = [];
    if (c.noResp) whats.push({ key: 'remind', label: this._cm('what_remind') });
    whats.push({ key: 'blank', label: this._cm('what_blank') });
    return whats;
  }

  contactRecommended(_c, whats) { return whats[0].key; }
  contactHasProblem(c) { return !!c.noResp; }

  // Which WHATs the club number may carry (Twilio 10DLC: the tracked
  // links) — none for a plain event; a game sends its game link and
  // registration form.
  clubTextWhats() { return []; }

  // The fh_events id every send is about.
  eventId() { return this.ev ? this.ev.fh_event_id : null; }

  // After a send: refresh what the cards say was sent.
  async afterContactSend() { await this._loadReminders(); }

  // The tracked RSVP reminder for some of a player's parents (mig 682),
  // one entry per parent with their own sign-in link.
  async _composeSends(what, channel, ids) {
    if (what !== 'remind') throw new Error(this._cm('why_club_what') || 'Not available here');
    const pid = Number(this._contactSheet.personId);
    const body = { person_id: pid, channel, fh_event_id: this.eventId() || 0, ...(ids.length ? { recipient_person_ids: ids } : {}) };
    const data = await this._postReminder('/api/rsvp-board/remind', body);
    await this._loadReminders();
    return data.sends || [data];
  }

  // The FH Texter message for one parent: the RSVP reminder (tracked,
  // with its sign-in link) or the coach's own words.
  async _relayMessage(what, c, t, personId, only) {
    if (what === 'blank') {
      const words = ((this._contactSheet && this._contactSheet.body) || '').trim();
      if (!words) throw new Error(this._cm('blank_empty'));
      return { href: this.buildSmsComposeHref({ to: (t && t.phone) || (c.st && c.st.phone) || '', body: words }), tokenId: 0, purpose: 'blank' };
    }
    if (what === 'remind') {
      const data = await this._postReminder('/api/rsvp-board/remind', { person_id: personId, channel: 'sms', fh_event_id: this.eventId() || 0, ...only });
      await this._loadReminders();
      return { href: data.sms_href, tokenId: data.token_id || 0, purpose: `remind:event:${this.eventId()}` };
    }
    throw new Error(this._cm('why_club_what') || 'Not available here');
  }

  // Not offered off a game (clubTextWhats is empty) — a game sends its
  // links from the club number.
  async _sendClubText() { return false; }

  // Each card's contact state (mig 649/683): who a text reaches (every
  // parent of a kid), opted in / STOPped / neither, mobile and email, the
  // latest reply.  Admins only — anyone else gets no sheet state.
  async _loadTextMarks() {
    const id = this.eventId();
    if (!id) { this.textMarks = null; return; }
    try {
      const body = await this._json(`/api/rsvp-board/text-marks?fh_event_id=${encodeURIComponent(id)}`);
      this.textMarks = { marks: body.marks || {}, optedIn: new Set(body.opted_in || []), people: body.people || {} };
    } catch (_err) {
      this.textMarks = null;
    }
  }

  // ---- Contact menu (mig 654) — every EventScreen's ✉ CONTACT sheet ----
  //
  // Moved up from Game Center 2026-10-27 so a practice card texts the way a
  // game card does.
  //
  // Owner 2026-10-23: "its confusing in game center what does what as far
  // as communication … and what works — needs to be more clear".  One
  // sheet per player: WHAT to send, HOW to send it, and beside every HOW
  // whether it works for this person or why not.  The sends are the same
  // tracked paths the old buttons used (squad notice, remind, club text,
  // registration form); the sheet only chooses between them.

  // 📣 The reminder's name in the popup: this event first, then the rest.
  _remindLabel() {
    const what = this.ev ? EventLabels.title(this.ev) : '';
    return this._cm('what_remind_event', { event: what }) || this._cm('what_remind') || `📣 RSVP reminder — ${what} first, then the rest they owe`;
  }
  _cm(tier, tokens) { return (window.MessageCopy && MessageCopy.block('contact_menu', tier, tokens)) || ''; }

  // The choices for one person: WHAT (only what applies to them) and, for
  // the chosen WHAT, every HOW with ok / why-not.
  _contactChoices(personId, what, toIds) {
    const c = (this._contactCtx || {})[personId] || {};
    const st = c.st;
    const cb = (tier, tokens) => (window.MessageCopy && MessageCopy.block('contact_box', tier, tokens)) || '';
    // WHAT — the kind decides (contactWhats); the one for this card's
    // problem is starred (owner 2026-10-24: "they recommend message to send").
    const whats = this.contactWhats(c);
    const rec = this.contactRecommended(c, whats);
    whats.forEach(x => { if (x.key === rec && this.contactHasProblem(c)) x.label += ` ${this._cm('recommended') || '⭐'}`; });
    const w = whats.some(x => x.key === what) ? what : rec;
    // TO (mig 682/683): every parent of a kid, each sent their own
    // message — owner 2026-10-24: "they are divorced so we want option to
    // send to both but sep".  One recipient = the card's own state.
    const recips = st && Array.isArray(st.recipients) && st.recipients.length
      ? st.recipients.map(r => ({ id: r.recipient_person_id, name: r.recipient_name || '', consent: r.consent || 'none',
                                  phone: r.phone || null, email: r.email || null }))
      : [{ id: null, name: c.name || '', consent: st ? st.consent : 'none', phone: st ? st.phone : true, email: st ? st.email : true }];
    const ticked = toIds ? recips.filter(r => toIds.includes(r.id)) : recips;
    const multi = ticked.length > 1;
    const one = ticked[0] || recips[0];
    const hasPhone = ticked.some(r => !!r.phone);
    const hasEmail = ticked.some(r => !!r.email);
    const anyStopped = ticked.some(r => r.consent === 'stopped');
    const allIn = ticked.length > 0 && ticked.every(r => r.consent === 'in');
    const regPhoneWhy = w === 'reg' && !(c.gap && c.gap.phone) ? cb('why_nophone') : '';
    const regEmailWhy = w === 'reg' && !(c.gap && c.gap.email) ? cb('why_noemail') : '';
    const noneWhy = ticked.length ? '' : this._cm('none_ticked');
    const hows = [
      { key: 'text',  label: this._cm('how_text'), why: noneWhy || (!hasPhone ? cb('why_nophone') : regPhoneWhy) },
      { key: 'email', label: this._cm('how_email'), why: noneWhy || (!hasEmail ? cb('why_noemail') : regEmailWhy) },
      { key: 'call',  label: this._cm('how_call'),  why: noneWhy || (hasPhone ? '' : cb('why_nophone')) },
    ];
    // 📲 Text's sub-options (mig 675; owner 2026-10-24: "inside each
    // option it has sub option and defaults to default but allows radio
    // button to change it for that message").  The default is the rule in
    // _textRoute — per parent when two are ticked ("Best for each").
    const r = this.relay;
    const clubWhy = this.clubTextWhats().includes(w) ? '' : this._cm('why_club_what');
    const relayWhy = !r ? '' : anyStopped ? this._cm('manual_why_stopped')
                   : !r.device ? this._cm('manual_why_unpaired') : !r.device.online ? this._cm('manual_why_offline')
                   : r.today + ticked.length > r.cap ? this._cm('manual_why_cap') : '';
    const device = r && r.device ? r.device.name : '';
    let vias;
    if (!multi) {
      vias = [
        { key: 'club',  label: this._cm('via_club'),
          why: one.consent === 'stopped' ? cb('why_stopped') : one.consent !== 'in' ? cb('why_none') : clubWhy },
        ...(r ? [{ key: 'relay', label: this._cm('via_relay', { device }), why: relayWhy }] : []),
        { key: 'paste', label: this._cm('via_paste'), why: '' },
      ];
    } else {
      const word = { club: this._cm('route_club_short'), relay: this._cm('route_relay_short'), manual: this._cm('route_paste_short') };
      const routes = ticked.map(t => `${t.name}: ${word[this._textRoute(w, t.consent).route]}`).join(' · ');
      vias = [
        { key: 'best',  label: this._cm('via_best', { routes }), why: '' },
        { key: 'club',  label: this._cm('via_club_all'), why: !allIn ? this._cm('why_not_all_in') : clubWhy },
        ...(r ? [{ key: 'relay', label: this._cm('via_relay_all', { device }), why: relayWhy }] : []),
        { key: 'paste', label: this._cm('via_paste_all'), why: '' },
      ];
    }
    const defVia = multi ? 'best' : { club: 'club', relay: 'relay', manual: 'paste' }[this._textRoute(w, one.consent).route];
    return { c, whats, what: w, hows, vias, defVia, recips, ticked };
  }

  // Which number a 📲 Text goes from (mig 673; owner 2026-10-24: "default
  // to using twilio phone for text. then fall back to my phone app if not
  // opted in"): the club number for an opted-in player's game link or
  // registration form, else FH Texter on the owner's phone, else copy &
  // paste.  Coaches without FH Texter (admins only) just paste.
  _textRoute(what, consent) {
    if (consent === 'in' && this.clubTextWhats().includes(what)) return { route: 'club' };
    const r = this.relay;
    if (!r) return { route: 'manual', why: '' };
    const why = consent === 'stopped' ? 'manual_why_stopped'
              : !r.device ? 'manual_why_unpaired'
              : !r.device.online ? 'manual_why_offline'
              : r.today >= r.cap ? 'manual_why_cap' : '';
    return why ? { route: 'manual', why: this._cm(why) } : { route: 'relay' };
  }

  _openContactSheet(personId, what = null) {
    const prev = this._contactSheet;
    this._contactSheet = { personId, what: what || (prev && prev.personId === personId ? prev.what : null), how: null, error: '', to: null };
    this._renderContactSheet();
  }

  _closeContactSheet() {
    this._contactSheet = null;
    document.getElementById('gc-contact-sheet')?.remove();
  }

  // The sheet lives on <body>, outside the screen's re-render, so the 15s
  // live poll never closes it under the coach's thumb.
  _renderContactSheet() {
    const sh = this._contactSheet;
    if (!sh) return this._closeContactSheet();
    const { c, whats, what, hows, vias, defVia, recips } = this._contactChoices(sh.personId, sh.what, sh.to);
    sh.what = what;
    if (!sh.to) sh.to = recips.map(r => r.id);
    if (!sh.via || (vias.find(v => v.key === sh.via) || {}).why) sh.via = defVia;
    const firstOk = hows.find(h => !h.why && h.key !== 'call');
    if (!sh.how || (hows.find(h => h.key === sh.how) || {}).why) sh.how = firstOk ? firstOk.key : 'call';
    const esc = (t) => this.escapeHtml(t == null ? '' : String(t));
    const radio = (group, key, label, on, why) => `
      <label style="display:flex; align-items:flex-start; gap:8px; padding:7px 8px; border-radius:8px; cursor:${why ? 'not-allowed' : 'pointer'};
                    background:${on ? 'rgba(2,132,199,0.18)' : 'transparent'}; opacity:${why ? 0.55 : 1};">
        <input type="radio" name="gc-cs-${group}" data-gc-cs-${group}="${key}" ${on ? 'checked' : ''} ${why ? 'disabled' : ''} style="margin-top:2px;">
        <span style="flex:1;">${esc(label)}${group !== 'what'
          ? `<br><span style="font-size:0.75rem; font-weight:700; color:${why ? '#fbbf24' : '#34d399'};">${esc(why ? '⚠ ' + why : this._cm('works'))}</span>` : ''}</span>
      </label>`;
    const title = this._cm('title', { name: c.name || '' });
    let el = document.getElementById('gc-contact-sheet');
    if (!el) {
      el = document.createElement('div');
      el.id = 'gc-contact-sheet';
      el.setAttribute('role', 'dialog');
      el.addEventListener('click', (e) => this._onContactSheetClick(e));
      el.addEventListener('input', (e) => {
        if (e.target.matches('[data-gc-cs-body]') && this._contactSheet) this._contactSheet.body = e.target.value;
      });
      document.body.appendChild(el);
    }
    el.style.cssText = 'position:fixed; inset:0; z-index:10001; background:rgba(0,0,0,0.55); display:flex; align-items:flex-end; justify-content:center;';
    el.innerHTML = `
      <div data-gc-contact style="width:100%; max-width:480px; max-height:90vh; overflow:auto; margin:0 12px 12px; padding:14px 16px;
                                   border-radius:14px; background:#0f172a; color:#f8fafc; border:1px solid #334155; font-size:0.9rem;">
        <div style="display:flex; justify-content:space-between; align-items:center; margin-bottom:8px;">
          <b style="font-size:1.02rem;">${esc(title)}</b>
          <button type="button" data-gc-cs-close style="border:none; background:none; color:#94a3b8; font-size:1.3rem; cursor:pointer;" aria-label="${esc(this._cm('cancel'))}">×</button>
        </div>
        ${recips.length > 1 ? `<div style="font-size:0.7rem; font-weight:800; letter-spacing:0.05em; opacity:0.6; margin:4px 0 2px;">${esc(this._cm('to').toUpperCase())}
            <span style="font-weight:600; letter-spacing:0; text-transform:none;">— ${esc(this._cm('to_hint'))}</span></div>
          <div style="display:flex; gap:6px; flex-wrap:wrap; margin-bottom:6px;">${recips.map(r => `
            <label style="display:flex; align-items:center; gap:6px; padding:6px 10px; border-radius:999px; cursor:pointer;
                          border:1px solid ${sh.to.includes(r.id) ? '#0284c7' : '#334155'}; background:${sh.to.includes(r.id) ? 'rgba(2,132,199,0.18)' : 'transparent'};">
              <input type="checkbox" data-gc-cs-to="${r.id}" ${sh.to.includes(r.id) ? 'checked' : ''}>
              <span>${esc(r.name)}</span></label>`).join('')}</div>` : ''}
        ${sh.how === 'call' ? '' : `<div style="font-size:0.7rem; font-weight:800; letter-spacing:0.05em; opacity:0.6; margin:4px 0 2px;">${esc(this._cm('what').toUpperCase())}</div>
        ${whats.map(x => radio('what', x.key, x.label, x.key === what, '')).join('')}`}
        <div style="font-size:0.7rem; font-weight:800; letter-spacing:0.05em; opacity:0.6; margin:10px 0 2px;">${esc(this._cm('how').toUpperCase())}</div>
        ${hows.map(h => radio('how', h.key, h.label, h.key === sh.how, h.why)
          + (h.key === 'text' && sh.how === 'text' && !h.why
             ? `<div style="margin-left:26px; border-left:2px solid #334155; padding-left:6px;">${vias.map(v => radio('via', v.key, v.label, v.key === sh.via, v.why)).join('')}
                ${what === 'blank' && (sh.via === 'relay' || sh.via === 'best') ? `<textarea data-gc-cs-body rows="4" maxlength="1600" placeholder="${esc(this._cm('blank_placeholder'))}"
                  style="width:100%; box-sizing:border-box; margin:6px 0 4px; padding:8px; border-radius:8px; border:1px solid #334155; background:#1e293b; color:#f8fafc; font:inherit; font-size:0.9rem;">${esc(sh.body || '')}</textarea>` : ''}</div>` : '')).join('')}
        <div style="display:flex; gap:8px; align-items:center; margin-top:12px;">
          <button type="button" data-gc-cs-send style="flex:1; padding:11px; border-radius:10px; border:none; cursor:pointer; font-weight:800; font-size:0.95rem; color:#fff; background:#0284c7;">${esc(sh.how === 'call' ? this._cm('call_go') : this._cm('send'))}</button>
          <span data-gc-remind-note data-gc-squad-note style="flex:1; font-size:0.75rem;">${sh.error ? `<span style="color:#f87171;">${esc(sh.error)}</span>` : ''}</span>
        </div>
      </div>`;
  }

  _onContactSheetClick(e) {
    const sh = this._contactSheet;
    if (!sh) return;
    if (e.target.id === 'gc-contact-sheet' || e.target.closest('[data-gc-cs-close]')) { this._closeContactSheet(); return; }
    const w = e.target.closest('[data-gc-cs-what]');
    if (w && !w.disabled) { sh.what = w.dataset.gcCsWhat; sh.how = null; sh.via = null; this._renderContactSheet(); return; }
    const to = e.target.closest('[data-gc-cs-to]');
    if (to) {
      const id = Number(to.dataset.gcCsTo);
      sh.to = to.checked ? [...new Set([...(sh.to || []), id])] : (sh.to || []).filter(x => x !== id);
      sh.how = null; sh.via = null;
      this._renderContactSheet();
      return;
    }
    const v = e.target.closest('[data-gc-cs-via]');
    if (v && !v.disabled) { sh.via = v.dataset.gcCsVia; this._renderContactSheet(); return; }
    const h = e.target.closest('[data-gc-cs-how]');
    if (h && !h.disabled) { sh.how = h.dataset.gcCsHow; this._renderContactSheet(); return; }
    const send = e.target.closest('[data-gc-cs-send]');
    if (send && !send.disabled) this._contactSend(send);
  }

  // Hand the choice to the sends it always was — once per ticked parent
  // (mig 682: each gets their own message, never one thread).  Text
  // routes are per parent under "Best for each".
  async _contactSend(btn) {
    const sh = this._contactSheet;
    const { c, what, hows, ticked } = this._contactChoices(sh.personId, sh.what, sh.to);
    const how = hows.find(x => x.key === sh.how);
    if (!how || how.why || !ticked.length) return;
    btn.dataset.personId = String(sh.personId);
    const ids = ticked.map(t => t.id).filter(id => id != null);
    const done = async () => { this._closeContactSheet(); await this.afterContactSend(); this._render(); };
    const fail = (msg) => {
      const note = btn.closest('[data-gc-contact]')?.querySelector('[data-gc-squad-note]');
      if (note) note.innerHTML = `<span style="color:#f87171;">${this.escapeHtml(msg)}</span>`;
      this._renderContactSheetError(btn);
    };
    const words = ((sh.body || '')).trim();
    const items = [];   // separate compose links, one per parent → DesktopSms.openMany
    try {
      if (how.key === 'call') {
        ticked.filter(t => t.phone).forEach(t => items.push({ name: t.name, label: `📞 ${t.name}`, href: `tel:${t.phone}` }));
        if (items.length === 1) window.location.href = items[0].href;
        else DesktopSms.openMany(items, { openEmail: (h) => { window.location.href = h; } });
        return this._closeContactSheet();
      }
      if (how.key === 'email') {
        if (what === 'blank') ticked.filter(t => t.email).forEach(t => items.push({ name: t.name, label: `✉ ${t.name}`, href: `mailto:${t.email}` }));
        else if (what === 'reg') items.push({ name: c.name, label: `✉ ${c.name}`, href: this.buildGmailComposeHref({ to: c.gap.email, subject: c.gap.subject || '', body: c.gap.body || '' }) });
        else (await this._composeSends(what, 'email', ids)).forEach(x => items.push({ name: x.recipient_name, label: `✉ ${x.recipient_name}`, href: x.gmail_href }));
        DesktopSms.openMany(items, { openEmail: (h) => /^mailto:/.test(h) ? (window.location.href = h) : this.openGmailCompose(h) });
        return done();
      }
      // 📲 Text: each ticked parent's route.
      const routeOf = (t) => sh.via === 'best'
        ? { club: 'club', relay: 'relay', manual: 'paste' }[this._textRoute(what, t.consent).route]
        : sh.via;
      const by = { club: [], relay: [], paste: [] };
      ticked.forEach(t => by[routeOf(t) || 'paste'].push(t));
      if (by.club.length) {
        btn.dataset.gcClubText = what === 'reg' ? 'reg_link' : 'game_link';
        if (!(await this._sendClubText(btn, by.club.map(t => t.id)))) return this._renderContactSheetError(btn);
      }
      for (const t of by.relay) {
        if (!(await this._sendViaPhone(btn, what, c, t))) return this._renderContactSheetError(btn);
      }
      if (by.paste.length) {
        if (what === 'blank') by.paste.filter(t => t.phone).forEach(t => items.push({ name: t.name, label: `💬 ${t.name}`, href: this.buildSmsComposeHref({ to: t.phone, body: words }) }));
        else if (what === 'reg') items.push({ name: c.name, label: `💬 ${c.name}`, href: this.buildSmsComposeHref({ to: c.gap.phone, body: c.gap.body || '' }) });
        else (await this._composeSends(what, 'sms', by.paste.map(t => t.id))).forEach(x => items.push({ name: x.recipient_name, label: `💬 ${x.recipient_name}`, href: x.sms_href }));
        DesktopSms.openMany(items);
      }
      return done();
    } catch (err) {
      return fail(err.message);
    }
  }

  _renderContactSheetError(btn) {
    const note = btn.closest('[data-gc-contact]')?.querySelector('[data-gc-squad-note]');
    if (this._contactSheet) this._contactSheet.error = note ? note.textContent : '';
    this._renderContactSheet();
  }


  // 📲 Text for a player not opted in (mig 673): the same tracked message
  // the copy-and-paste path builds — game link, RSVP reminder or the
  // registration form — queued to FH Texter instead, one text, one click.
  // If the phone refuses it (offline, cap, STOP) the paste panel opens
  // with that same text, so nothing is lost.
  async _sendViaPhone(btn, what, c, t) {
    const personId = Number(btn.dataset.personId);
    const note = btn.closest('[data-gc-contact]')?.querySelector('[data-gc-squad-note]');
    btn.disabled = true;
    btn.textContent = '⏳';
    let href = '', tokenId = 0, purpose = '';
    const only = t && t.id != null ? { recipient_person_ids: [t.id] } : {};
    try {
      ({ href, tokenId, purpose } = await this._relayMessage(what, c, t, personId, only));
    } catch (err) {
      if (note) note.innerHTML = `<span style="color:#f87171;">${this.escapeHtml(err.message)}</span>`;
      btn.disabled = false;
      return false;
    }
    const { to, body } = DesktopSms.parse(href);
    let res = null, data = {};
    try {
      res = await this.auth.fetch('/api/phone-relay/texts', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ to: to[0] || '', body, for_person_id: personId, purpose, magic_link_token_id: tokenId }) });
      data = await res.json().catch(() => ({}));
    } catch (err) { data = { error: err.message }; }
    if (!res || !res.ok) {
      this._closeContactSheet();
      DesktopSms.open(href);
      const why = this._cm('relay_fell_back', { error: data.error || (res ? `HTTP ${res.status}` : '?') });
      setTimeout(() => {
        const slot = document.querySelector('#fh-desktop-sms [data-ds-relay]');
        if (slot) slot.insertAdjacentHTML('beforebegin', `<div style="color:#fbbf24; font-size:0.82rem; margin:6px 0;">⚠ ${this.escapeHtml(why)}</div>`);
      }, 50);
    }
    btn.disabled = false;
    return true;
  }


  async _postReminder(path, payload) {
    const headers = { 'Content-Type': 'application/json' };
    if (this.auth && this.auth.token) headers['Authorization'] = `Bearer ${this.auth.token}`;
    const res = await fetch(path, { method: 'POST', headers, credentials: 'same-origin', body: JSON.stringify(payload) });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
    return data;
  }

  _sentWhen(iso) {
    return new Date(iso).toLocaleString('en-US', { weekday: 'short', hour: 'numeric', minute: '2-digit' });
  }

  // ── events ──────────────────────────────────────────────────────────
  _wire() {
    // A fold opened or closed by the coach stays that way (toggle does not
    // bubble — listen in the capture phase).
    this.element.addEventListener('toggle', (e) => {
      const d = e.target.matches && e.target.matches('[data-ec-fold]') ? e.target : null;   // that fold only, never a parent
      if (d) this.folds.set(d.dataset.ecFold, d.open);
    }, true);
    this.element.addEventListener('change', (e) => {
      const cpBehalf = e.target.closest('[data-gc-cp-behalf]');
      if (cpBehalf) this.carpoolPanel.behalf(cpBehalf.value);
      const cpDep = e.target.closest('[data-gc-cp-dep-add]');
      if (cpDep) this.carpoolPanel.departureAdd(cpDep.dataset.gcCpDepAdd, cpDep.value);
    });
    this.element.addEventListener('click', (e) => {
      if (this._sheetClick(e)) return;
      const t = (sel) => e.target.closest(sel);
      let el;
      if ((el = t('[data-ec-tap-person]'))) { this._openPersonSheet(Number(el.dataset.ecTapPerson)); return; }
      if ((el = t('[data-ec-group-msg]'))) { this._onGroupMessage(el); return; }
      if ((el = t('[data-ec-rollcall]'))) { this._onRollCall(el); return; }
      if ((el = t('[data-ec-contact-pill]'))) { this._contactOpen = !this._contactOpen; this._render(); return; }
      if ((el = t('[data-ec-see-as]'))) { this.seeAs = el.dataset.ecSeeAs || null; this._render(); return; }
      if ((el = t('[data-ec-post]'))) { this._onPostAction(el); return; }
      if ((el = t('[data-ec-pill]'))) {
        this.pill = el.dataset.ecPill;
        this.onPill(this.pill);
        this._render();
        this.syncHash();
        return;
      }
      // Your answer box (every event) — Going / Not Going.
      if ((el = t('[data-gc-avail]')) && !el.disabled) { this._setMyAvailability(el); return; }
      if (this._playersPaneClick(t)) return;
      if ((el = t('[data-gc-cp]'))) { this.carpoolPanel.click(el, this.element); return; }
      if ((el = t('[data-sp-open],[data-sp-plans],[data-sp-edit],[data-sp-reset],[data-sp-add],[data-sp-pick],[data-sp-del],[data-sp-move],[data-sp-min]'))
          && this.sessionPanel.click(el, this.element)) { if (e && e.preventDefault) e.preventDefault(); return; }
      this.onClick(t, e);
    });
  }

  // The 👥 All Players list's own buttons — shared with Game Center, which
  // draws the same list on its 👥 pill (one Event Center, owner 11/11).
  // true = handled.
  _playersPaneClick(t) {
    let el;
    if ((el = t('[data-ec-jobs]'))) { this.navigation.goTo('jobs', { eventId: this.ev.fh_event_id }); return true; }
    if ((el = t('[data-ec-draft-open]'))) { this._panelDraftOpen(Number(el.dataset.ecDraftOpen)); return true; }
    if ((el = t('[data-ec-mark-all]'))) {
      this._markAllPresent(el.dataset.ecMarkAll.split(',').map(Number).filter(Boolean));
      return true;
    }
    if ((el = t('[data-ec-att]'))) {
      this._markAttendance(Number(el.dataset.personId), el.dataset.ecAtt, el.dataset.active === '1');
      return true;
    }
    if ((el = t('[data-ec-contact-open]'))) { this._openContactSheet(Number(el.dataset.ecContactOpen)); return true; }
    if ((el = t('[data-ec-rsvp]')))       { this._setRsvp(Number(el.dataset.personId), el.dataset.ecRsvp, el.dataset.active === '1'); return true; }
    if ((el = t('[data-ec-remind-all]'))) { this._remindAll(el); return true; }
    if ((el = t('[data-ec-revoke]'))) { this._revokeInvite(Number(el.dataset.ecRevoke)); return true; }
    return false;
  }

  // ── ⋯ the shared player sheet (owner 11/11: one popup, same tabs on
  // every screen) ─────────────────────────────────────────────────────
  // The person behind a card: this event's RSVP row (every kind has one).
  _sheetPerson(pid) {
    const r = this._eventPersonRow(pid);
    return r ? { personId: Number(pid), firstName: r.first_name || r.name || '', lastName: r.last_name || '', returnTo: 'event-center' }
             : { personId: Number(pid), firstName: '', lastName: '', returnTo: 'event-center' };
  }
  // A ⋯ tap on a card (not one inside the open sheet) → the sheet.
  _sheetClick(e) {
    const btn = e.target.closest && e.target.closest('[data-player-sheet]');
    if (!btn || btn.closest('.player-sheet') || !window.PlayerSheet) return false;
    const pid = Number(btn.dataset.playerSheet);
    if (!pid) return false;
    this._openPersonSheet(pid);
    return true;
  }

  // ── one player card ─────────────────────────────────────────────────
  // Every EventScreen draws its people the same way (owner 2026-10-27:
  // "same behaviour for practice and game except where we have to
  // differ"): a card with the name and its chips on the left, the quick
  // controls on the right, then the kind's own rows — a game's zone,
  // position and eligibility lines, a practice's groups and attendance —
  // in an auto-fill grid, under a section heading or inside a fold that
  // stays as the coach left it.  The kinds fill the slots; the shape is
  // here.
  static ensureCardStyles() {
    if (document.getElementById('ev-card-styles')) return;
    const st = document.createElement('style');
    st.id = 'ev-card-styles';
    st.textContent = `
      [data-ec-tap-person] { cursor:pointer; }
      .ev-grid { display:grid; grid-template-columns:repeat(auto-fill, minmax(270px, 1fr)); gap:6px; }
      .ev-card { border:1px solid var(--border-color); border-radius:8px; background:var(--bg-secondary); overflow:hidden; min-width:0; font-size:0.9rem; }
      .ev-card-in { padding:7px 10px; }
      .ev-card-head { display:flex; align-items:center; justify-content:space-between; gap:8px; }
      .ev-card-name { display:flex; align-items:center; gap:6px; min-width:0; flex-wrap:wrap; font-weight:700; overflow-wrap:anywhere; }
      .ev-card-right { display:flex; align-items:center; gap:6px; flex-shrink:0; }
      .ev-sec { display:flex; justify-content:space-between; align-items:baseline; gap:8px; margin:var(--space-3) 0 6px;
                font-size:0.78rem; font-weight:800; letter-spacing:0.03em; text-transform:uppercase; }
      .ev-fold { margin:var(--space-3) 0; }
      .ev-fold > summary { cursor:pointer; font-size:0.78rem; font-weight:800; letter-spacing:0.03em; text-transform:uppercase; padding:4px 0; }
      .ev-none { padding:6px 2px; opacity:0.6; font-size:0.85em; }
      .ev-panel { margin-top:10px; border:1px solid var(--border-color); border-radius:12px; padding:8px 12px; }
      .ev-panel > summary { cursor:pointer; font-size:0.78rem; font-weight:800; padding:2px 0; }
      .ev-panel[open] > summary { margin-bottom:6px; }`;
    document.head.appendChild(st);
  }

  // One card.  name / right / body are html; banner sits over the card (a
  // game's registration-gap warning), cls styles the whole card, attrs
  // are extra attributes (data-person-row …).
  // sheet = the person id when the viewer is staff: the card's ⋯ opens the
  // shared player sheet (PlayerSheet — same tabs as #payments / #teams).
  cardHtml({ id = '', name = '', right = '', body = '', banner = '', cls = '', attrs = '', sheet = null } = {}) {
    EventScreen.ensureCardStyles();
    if (sheet && window.PlayerSheet) right = `${right || ''}${PlayerSheet.button(String(sheet), { compact: true, tab: 'person' })}`;
    return `<div${id ? ` id="${id}"` : ''} class="ev-card ${cls}" ${attrs}>${banner}<div class="ev-card-in">
        <div class="ev-card-head"><span class="ev-card-name">${name}</span>${right ? `<span class="ev-card-right">${right}</span>` : ''}</div>
        ${body}
      </div></div>`;
  }

  cardGridHtml(cards, empty = 'None yet') {
    EventScreen.ensureCardStyles();
    return cards.length ? `<div class="ev-grid">${cards.join('')}</div>` : `<div class="ev-none">${empty}</div>`;
  }

  // 📇 Group CONTACT (owner 11/17 "why … can i not message all players
  // going, not going etc. where is contact button. all screens should have
  // contact button!"): one button per section — the same 💬 / ✉ group
  // composer #teams' column titles open (BulkMessageComposer); every parent
  // of a kid rides along (the card's own contact rows, mig 682).  Staff only
  // (viewer.canContact), once the contact rows have loaded.
  _groupContactHtml(key, label, list) {
    if (!this.viewer.canContact() || !this.textMarks || !window.RosterMessaging || !window.BulkMessageComposer) return '';
    const people = (list || []).filter(r => r && r.person_id != null);
    if (!people.length) return '';
    const info = RosterMessaging.collect(people.map(r => this._groupMsgPerson(r)), (p) => p.contact);
    this._groupMsg = this._groupMsg || new Map();
    this._groupMsg.set(key, { label, people });
    const cp = (tier, tokens, fb) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens)) || fb;
    const word = (window.MessageCopy && MessageCopy.block('contact_popup', 'button')) || 'CONTACT';
    const btn = (kind, icon, n) => `<button type="button" class="ec-send" data-ec-group-msg="${this.escapeHtml(key)}" data-kind="${kind}" ${n ? '' : 'disabled'}
        title="${this.escapeHtml(kind === 'email' ? cp('group_email_tip', { n }, `Email ${n} (BCC)`) : cp('group_text_tip', { n }, `Text ${n}`))}"
        style="background:#334155; padding:3px 10px; font-size:0.74rem; ${n ? '' : 'opacity:0.4;'}">${icon} ${n}</button>`;
    const missing = info.noPhone.length || info.noEmail.length
      ? `<span style="font-size:0.7rem; opacity:0.7;">${this.escapeHtml(cp('group_missing', { phone: info.noPhone.length, email: info.noEmail.length }, `${info.noPhone.length} no mobile · ${info.noEmail.length} no email`))}</span>` : '';
    return `<div style="display:flex; gap:6px; align-items:center; flex-wrap:wrap; margin:0 0 6px;">
        <span style="font-size:0.74rem; font-weight:800; padding:2px 8px; border-radius:3px; background:#334155; color:#fff; white-space:nowrap;">📇 ${this.escapeHtml(word)} · ${people.length}</span>
        ${btn('sms', '💬', info.phones.length)}${btn('email', '✉', info.emails.length)}${missing}
      </div>`;
  }
  _groupMsgPerson(r) {
    const st = (this.textMarks && this.textMarks.people && this.textMarks.people[String(r.person_id)]) || null;
    const rows = st ? (Array.isArray(st.recipients) && st.recipients.length ? st.recipients : [st]) : [];
    return { personId: r.person_id, fullName: r.name || [r.first_name, r.last_name].filter(Boolean).join(' '),
             contact: { extra: rows.map(x => ({ phone: x.phone || null, email: x.email || null })) } };
  }
  _onGroupMessage(el) {
    const g = this._groupMsg && this._groupMsg.get(el.dataset.ecGroupMsg);
    if (!g || el.disabled) return;
    const kind = el.dataset.kind;
    const info = RosterMessaging.collect(g.people.map(r => this._groupMsgPerson(r)), (p) => p.contact);
    if (kind === 'email' ? !info.emails.length : !info.phones.length) return;
    const ev = this.ev || {};
    // The event as players know it (EventLabels.title — never the raw gcal
    // title, the admins' shorthand) + when.  Owner 11/18: "message a group
    // on an event should focus on that event … can't have custom url but
    // should mention the event in particular" — so the box opens with one
    // line naming it (event_center group_body, mig 1470), no link; the
    // sender writes the rest.
    const what = [EventLabels.title(ev), EventLabels.when(ev)].filter(Boolean).join(' · ');
    const where = EventLabels.homeSetup(ev) || ev.location || '';
    const plain = String(g.label).replace(/<[^>]*>/g, '').replace(/&amp;/g, '&');
    const scope = (window.MessageCopy && MessageCopy.block('event_center', 'group_scope', { group: plain, event: what })) || `${plain} — ${what}`;
    const subject = (window.MessageCopy && MessageCopy.block('event_center', 'group_subject', { event: what })) || what;
    const ask = el.dataset.ecGroupMsg === 'reserves';   // 📣 Ask Reserves (mig 1530)
    // Every group message says where to answer (owner 11/23 "doesnt tell
    // them to goto fh and set rsvp … this needs universal fixing", mig
    // 1738): a group can't carry anyone's own sign-in link, so {link} is
    // this event on footballhome.org; the – No response group opens with
    // the RSVP ask itself (group_body_noresp).
    const link = this.eventId() ? `${location.origin}/#event/${this.eventId()}` : location.origin;
    const mc = (tier) => window.MessageCopy && MessageCopy.block('event_center', tier, { event: what, where, link });
    const noresp = el.dataset.ecGroupMsg === 'contact:noresp' || plain === String(mc('sec_noresp') || '– No response');
    const body = (ask && mc('ask_standby_body')) || (noresp && mc('group_body_noresp'))
      || mc('group_body') || `${what}${where ? ` @ ${where}` : ''}\n${link}\n`;
    BulkMessageComposer.open({ screen: this, kind, info, entry: { scope, preset: { label: '', subject, body } },
      onSent: (n) => {
        el.textContent = `✓ ${n}`;
        // Logged as a reminder for THIS event, per person (mig 1562): a
        // missed-RSVP fine needs one (owner 11/19 "never a fine for no
        // rsvp unless there was a reminder sent").
        const id = this.eventId ? this.eventId() : 0;
        if (id && this.auth) this.auth.fetch('/api/rsvp-board/log-ask', {
          method: 'POST', headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ fh_event_id: Number(id), channel: kind === 'email' ? 'email' : 'sms',
                                 person_ids: g.people.map(r => Number(r.person_id)).filter(Boolean) }),
        }).catch(() => {});
      } });
  }

  // A heading "Label (n)" with an aside on the right (a present count),
  // then whatever sits over the cards, then the cards.
  cardSectionHtml(label, n, grid, { aside = '', top = '' } = {}) {
    EventScreen.ensureCardStyles();
    return `<div class="ev-sec"><span>${label} (${n})</span>${aside ? `<span>${aside}</span>` : ''}</div>${top}${grid}`;
  }

  // The same, folded.  foldAttr/key name the fold so the screen can keep it
  // open across a refresh; open is whether it is open now.
  cardFoldHtml(foldAttr, key, open, label, n, grid, { aside = '', top = '' } = {}) {
    EventScreen.ensureCardStyles();
    return `<details class="ev-fold" ${foldAttr}="${key}" ${open ? 'open' : ''}>
        <summary>${label} (${n})${aside ? ` · ${aside}` : ''}</summary>
        ${n ? top : ''}${grid}
      </details>`;
  }

  // ── render ──────────────────────────────────────────────────────────
  _when(ev) { return EventLabels.when(ev); }
  _kindOf(ev) { return EventLabels.kindOf(ev); }
  _isPast(ev) { return EventLabels.isPast(ev); }

  // Who is looking, for THIS event (lib/viewer.js): PlayerViewer →
  // CoachViewer → AdminViewer.  The attendance GET's viewer_tier once it has
  // landed (Game Center fills its own att with a viewer too), the feed's
  // viewer_tier before that.  Every gate on this screen asks it.
  get viewer() {
    const real = this.realViewer;
    // 👀 See as (slice 4): a coach / admin dropped to a lower tier on this
    // event gets that tier's Viewer — the same panels, filtered lower.
    if (this.seeAs && Viewer.RANK[this.seeAs] < real.rank) return Viewer.for(this.seeAs);
    return real;
  }

  // Who they really are on this event, ignoring 👀 See as.
  get realViewer() {
    const a = this.att;
    if (a && a.viewer) return a.viewer;
    return Viewer.for(this.ev && this.ev.viewer_tier);
  }

  // The 👀 See as bar: coach → See as player; admin → See as coach / player;
  // while viewing lower, a banner + back.  Words: event_center see_as_*
  // (mig 1368).
  _seeAsHtml() {
    const real = this.realViewer;
    if (!this.att || real.rank < 1) return '';
    const cp = (tier, tokens, fb) => (window.MessageCopy && MessageCopy.has && MessageCopy.has('event_center', tier))
      ? MessageCopy.block('event_center', tier, tokens) : fb;
    const esc = (t) => this.escapeHtml(t);
    // Inline-styled so it looks the same on Game Center (no .ec-chip there).
    const btn = (attr, label) => `<button type="button" ${attr}
        style="padding:5px 12px; border-radius:999px; cursor:pointer; font-weight:600; font-size:0.8rem;
               border:1px solid var(--border-color); background:var(--bg-secondary); color:var(--text-primary);">${esc(label)}</button>`;
    if (this.seeAs && Viewer.RANK[this.seeAs] < real.rank) {
      const word = cp(`tier_${this.seeAs}`, {}, `a ${this.seeAs}`);
      return `<div style="display:flex; gap:8px; align-items:center; justify-content:space-between; flex-wrap:wrap;
                         margin:0 0 10px; padding:6px 10px; border-radius:8px; background:rgba(59,130,246,0.15); border:1px solid rgba(59,130,246,0.5);">
          <span style="font-size:0.8rem; font-weight:700;">${esc(cp('see_as_on', { tier: word }, `👀 Viewing as ${word} — this is what they see`))}</span>
          ${btn('data-ec-see-as=""', cp('see_as_back', {}, '↩ Back to my view'))}
        </div>`;
    }
    const lower = [];
    // 📷 / 🖨️ from this event (lib/event-posts.js — the old #calendar tap
    // menu, owner 11/16).  Admins; a game's posts are Game Center's pills,
    // so a game gets the flyer only.
    if (real.rank >= 2 && window.EventPosts && this.ev) {
      if (this.ev.kind !== 'match') lower.push(btn('data-ec-post="post"', cp('post_btn', {}, '📷 Instagram post')));
      lower.push(btn('data-ec-post="flyer"', cp('flyer_btn', {}, '🖨️ Flyer')));
    }
    if (real.rank >= 2) lower.push(btn('data-ec-see-as="coach"', cp('see_as_coach', {}, '👀 See as coach')));
    lower.push(btn('data-ec-see-as="player"', cp('see_as_player', {}, '👀 See as player')));
    return this._menuNavHtml(`<div style="display:flex; gap:6px; justify-content:flex-end; flex-wrap:wrap; margin:0 0 8px;">${lower.join('')}</div>`);
  }

  // 📷 / 🖨️ on the 👀 bar (EventScreen and Game Center both wire it here).
  _onPostAction(el) {
    if (!this.ev || !window.EventPosts || this.realViewer.rank < 2) return;
    if (el.dataset.ecPost === 'flyer') EventPosts.flyer(this.navigation, this.ev);
    else EventPosts.post(this.navigation, this.ev);
  }

  // Invites are for an event still to come.  Loads ask the REAL viewer, so
  // they are in hand when a coach comes back from 👀 See as player.
  _canInvite() { return this.realViewer.canInvite() && !this._isPast(this.ev); }

  _render() {
    const body = this.find('#ec-body');
    if (!body) return;
    if (this.error) { body.innerHTML = `<div class="empty-state" style="text-align:center; opacity:0.8;">${this.escapeHtml(this.error)}</div>`; return; }
    if (!this.ev) { body.innerHTML = `<div style="text-align:center; opacity:0.7; padding:var(--space-6);">Loading…</div>`; return; }
    body.innerHTML = this._eventHtml();
    this._syncExtrasMenu();
    // 🆘 a coach cover ask on this event (mig 1640) — coaches / admins only.
    if (window.CoachCoverBanner) CoachCoverBanner.mount(body, this);
  }

  // The big pill row (lib/event-pills.js — Game Center's row), then the
  // lit pill's body.
  _eventHtml() {
    const ev = this.ev;
    // PlayerViewer: just the one page (eventPillKeys) — no Groups / Plan tabs.
    const keys = this.viewer.eventPillKeys(ev);
    const pills = this.pills(ev).filter(p => !keys || keys.includes(p.key));
    if (!pills.some(p => p.key === this.pill)) this.pill = 'players';
    return `
      ${this._seeAsHtml()}
      ${pills.length > 1 ? this._menuNavHtml(EventPills.row(pills, this.pill, { attr: 'data-ec-pill', escapeHtml: (t) => this.escapeHtml(t), label: 'Event' })) : ''}
      ${this._availOnGraphic() ? '' : this._myAvailBlockHtml()}
      ${this._panelDraftButtons('data-ec-draft-open')}
      ${ev.kind === 'match' ? this._oppContactsHtml() : ''}
      ${this.pillHtml(this.pill)}
      ${this.cpError ? `<div style="font-size:0.75rem; color:#f59e0b; margin-top:6px;">${this.escapeHtml(this.cpError)}</div>` : ''}`;
  }

  // ── Your answer (every event; owner 11/11: "they should look the same
  // except where they need to look diff") ─────────────────────────────
  // Going / Not Going for you and each of your kids, or 🙋 call-in, at
  // the top of every Event Center event.  Kinds may say which row is
  // "this event" (_myAvailEvent) and react to a save (Game Center drops
  // a standby card).
  _myAvailEvent() { return this.ev; }
  _myAvailEvents() { return this.ev ? [this.ev] : []; }
  // After your answer saved: redraw, so your card in 👥 All Players moves too.
  _onMyAvailabilitySaved(_data) { this._render(); return true; }

  _myAvailabilityRows() {
    const ev = this._myAvailEvent();
    if (!ev) return null;
    const kids = Array.isArray(ev.guardian_targets) ? ev.guardian_targets : [];
    const rsvps = Array.isArray(ev.rsvps) ? ev.rsvps : [];
    const rows = [];
    if (ev.my_rsvp_eligible !== false && (ev.my_rsvp_eligible === true || !kids.length))
      rows.push({ personId: null, name: 'You', response: ev.my_rsvp || null });
    for (const kid of kids)
      rows.push({ personId: kid.person_id, name: kid.name || 'Your player',
                  response: (rsvps.find(r => r && r.person_id === kid.person_id) || {}).response || null });
    return { ev, rows };
  }

  _myAvailabilityHtml() {
    const mine = this._myAvailabilityRows();
    if (!mine || !mine.rows.length) return '';
    const { ev, rows } = mine;
    // Words: event_center answer_* (mig 1276); {what} = game / practice /
    // pickup / event, so every kind reads right.
    const what = ev.kind === 'match' ? 'game' : ev.kind === 'practice' ? 'practice' : ev.kind === 'pickup' ? 'pickup' : 'event';
    const cp = (tier, fb) => (window.MessageCopy && MessageCopy.has && MessageCopy.has('event_center', tier))
      ? MessageCopy.block('event_center', tier, { what }) : fb;
    const end = new Date(ev.ends_at || ev.starts_at).getTime() + (ev.ends_at ? 0 : 2 * 60 * 60 * 1000);
    const closed = end < Date.now() ? cp('answer_over', `This ${what} is over`)
      : (ev.rsvps_open_now === false ? cp('answer_not_open', `Availability is not open for this ${what} yet`) : '');
    const word = (r) => r === 'yes' ? '✅ Going' : r === 'no' ? '❌ Not Going' : r === 'maybe' ? '❔ Maybe' : '— Not answered yet';
    const btn = (row, response, label, colour) => {
      const active = row.response === response;
      return `<button type="button" data-gc-avail="${response}" ${row.personId ? `data-person-id="${row.personId}"` : ''}
                      ${closed ? `disabled title="${this.escapeHtml(closed)}"` : ''}
                      style="padding:${this._availOnGraphic() ? '9px 22px' : '6px 12px'}; border-radius:8px; font-weight:800; font-size:${this._availOnGraphic() ? '15px' : '0.78rem'}; cursor:${closed ? 'default' : 'pointer'};
                             border:2px solid ${colour}; color:#fff; background:${active ? colour : 'transparent'}; opacity:${closed ? 0.45 : 1};">${label}</button>`;
    };
    // One line per person, the buttons say the answer (owner 11/18 "too much
    // space for the your availability … too busy. needs to be more concise"):
    //   [GOING] [NOT GOING]   the filled one is the answer — no other words
    //   (owner 11/18 "just leave the boxes GOING NOT GOING"); a kid's line has the kid's name
    // No heading, no "You · ✅ Going", no "Plans changed?" note — the line
    // under it only speaks when the event is over / not open, or on an error.
    void word;
    // On the graphic (Viewer.eventAvailOnGraphic): centred, bigger.
    const onG = this._availOnGraphic();
    return `
      <div style="margin:0 0 ${onG ? 0 : 10}px; display:flex; flex-direction:column; gap:6px;">
        ${rows.map(row => `
          <div style="display:flex; align-items:center; gap:10px; flex-wrap:wrap; ${onG ? 'justify-content:center;' : ''}">
            ${row.personId ? `<span style="font-weight:800; min-width:4.5em;">${this.escapeHtml(row.name)}</span>` : ''}
            ${btn(row, 'yes', cp('answer_yes', 'GOING'), '#16a34a')}
            ${btn(row, 'no', cp('answer_no', 'NOT GOING'), '#dc2626')}
          </div>`).join('')}
        <div data-gc-avail-msg style="font-size:0.72rem; opacity:0.75; ${closed ? '' : 'display:none;'}">${this.escapeHtml(closed)}</div>
      </div>`;
  }

  // A line under Your availability (the same slot a failed save uses).
  _availMsg(text) {
    const msg = this.element && this.element.querySelector('[data-gc-avail-msg]');
    if (msg) { msg.style.display = ''; msg.innerHTML = `<span style="color:#fbbf24;">${this.escapeHtml(text)}</span>`; }
  }

  _paintMyAvailability() {
    const slot = this.element && this.element.querySelector('[data-gc-my-avail]');
    if (slot) slot.innerHTML = this._myAvailabilityHtml();
  }

  // Tapping the answer you already gave clears it, like #my.
  async _setMyAvailability(btn) {
    const mine = this._myAvailabilityRows();
    if (!mine) return;
    if (this._viewAsReadOnly()) { this._availMsg(this._viewAsReadOnly()); return; }
    const { ev } = mine;
    const response = btn.dataset.gcAvail === 'no' ? 'no' : 'yes';
    const personId = btn.dataset.personId ? Number(btn.dataset.personId) : null;
    const row = mine.rows.find(r => r.personId === personId);
    const clearing = row && row.response === response;
    const payload = { fh_event_id: ev.fh_event_id };
    if (!clearing) payload.response = response;
    if (personId) payload.person_id = personId;
    btn.disabled = true;
    try {
      const res = await this.auth.fetch('/api/calendar/rsvp', {
        method: clearing ? 'DELETE' : 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
      if (data.sms_opt_in && window.SmsOptInAsk) SmsOptInAsk.show(data.sms_opt_in);   // 📲 mig 647
      if (data.reg_ask && window.RegAsk) RegAsk.show(data.reg_ask);   // 📝 mig 725
      const final = clearing ? null : ((data.rsvp && data.rsvp.response) || response);
      if (!personId) ev.my_rsvp = final;
      const rsvpPersonId = personId || (data.rsvp && data.rsvp.person_id) || data.person_id;
      if (rsvpPersonId) {
        const rsvps = Array.isArray(ev.rsvps) ? ev.rsvps : (ev.rsvps = []);
        const existing = rsvps.find(r => r && r.person_id === rsvpPersonId);
        if (existing) existing.response = final;
        else if (final) rsvps.push({ person_id: rsvpPersonId, response: final, created_via: 'manual' });
      }
      if (!this._onMyAvailabilitySaved(data)) this._paintMyAvailability();
      // 📅 Then the rest of the week (lib/week-ask.js, owner 11/17: "we
      // send them to an event if they set it then we hit them with why not
      // set all for week") — once per event per visit, every section.
      if (!clearing && window.WeekAsk) WeekAsk.maybeShow(this.auth, ev);
    } catch (err) {
      btn.disabled = false;
      const msg = this.element.querySelector('[data-gc-avail-msg]');
      if (msg) { msg.style.display = ''; msg.innerHTML = `<span style="color:#f87171;">Could not save: ${this.escapeHtml(err.message)}</span>`; }
    }
  }

  _attendanceCell(personId) {
    if (!this.att) return '<span style="opacity:0.35;">…</span>';
    const entry = this.att.roster.get(personId);
    const status = entry && entry.status;
    if (!this.viewer.canMark()) {
      const meta = EventScreen.ATTENDANCE.find(s => s.id === status);
      return meta
        ? `<span class="ec-badge" style="background:${meta.color};" title="${meta.label}">${meta.letter}</span>`
        : `<span style="opacity:0.4;" title="Not marked">—</span>`;
    }
    const saving = this.saving.has(`att:${personId}`);
    return `<span style="display:inline-flex; gap:4px;">${EventScreen.ATTENDANCE.map(s => {
      const active = status === s.id;
      return `<button type="button" class="ec-att" data-ec-att="${s.id}" data-person-id="${personId}"
                data-active="${active ? '1' : '0'}" ${saving ? 'disabled' : ''}
                title="${active ? `${s.label} — tap to clear` : s.label}"
                style="border:1px solid ${s.color}; background:${active ? s.color : 'transparent'};
                       color:${active ? '#fff' : s.color};">${s.letter}</button>`;
    }).join('')}</span>`;
  }

  // Who's Coming, laid out like Game Center's RSVP sections (owner
  // 2026-10-26: "i like the rsvp situaiton in game center and want that for
  // practice"): one card per player, Going first, then Not going and No
  // response as folds that stay as the coach left them.  A card carries
  // everything a coach does to that player here — the RSVP override (club
  // admins, can_set_rsvp), the group swatches (practice groups / pickup
  // teams take the place of a game's starters and bench), attendance
  // P/A/L/E, and on No response the reminder buttons.  Coaches close the
  // section of their answer with the same cards and reminders, counted
  // beside the players, never in the player count (owner 2026-10-06,
  // 2026-11-02, 2026-11-23).
  // { unplacedOnly }: just the game's ⚠️ Going · Not placed yet block
  // (Game Center draws it atop ⚔️ Starters & Bench too, owner 11/11).
  _comingHtml({ unplacedOnly = false } = {}) {
    // 💤 Inactive (mig 945; owner 2026-11-03: "show in sep section on all
    // screens including event center so i don't bother with them"): their
    // own closed fold, never No response / Not going / a reminder.  The
    // server keeps them out of rsvps except a practice answer of theirs.
    const inactive = Array.isArray(this.ev.inactive) ? this.ev.inactive : [];
    const inactiveIds = new Set(inactive.map(r => r.person_id));
    const rsvps = (Array.isArray(this.ev.rsvps) ? this.ev.rsvps : [])
      .filter(r => r && (r.is_coach || r.response === 'yes' || !inactiveIds.has(r.person_id)));
    const nameOf = (r) => r.name || [r.first_name, r.last_name].filter(Boolean).join(' ') || 'Unknown';
    const present = (list) => list.filter(r => {
      const e = this.att && this.att.roster.get(r.person_id);
      return e && (e.status === 'present' || e.status === 'late');
    }).length;
    // An invited player stays in No response with the team (owner
    // 2026-11-04: "if he is not with the others i will forget about him");
    // the chip says which way he came, as the #teams Team pill does (mig
    // 1024): ⭐ CALL-UP · Liga 1 / ⭐ CALL-DOWN · APSL / 🎟 INVITED.
    const chipHtml = (r) => {
      if (!r.is_callup) return r.is_coach ? `<span style="margin-left:6px; font-size:0.68rem; opacity:0.6;">coach</span>` : '';
      const b = r.callup_badge || {};
      const tier = b.dir === 'up' ? 'chip_callup_up' : b.dir === 'down' ? 'chip_callup_down' : 'chip_invited';
      const from = b.from || r.callup_from || '';
      const text = (window.MessageCopy && MessageCopy.block('event_center', tier, { from }))
        || `🎟 Called up${from ? ' · ' + from : ''}`;
      return `<span title="Invited${r.callup_from ? ' from ' + this.escapeHtml(r.callup_from) : ''}"
               style="margin-left:6px; padding:0 6px; border-radius:999px; background:rgba(245,158,11,0.18);
                      border:1px solid rgba(245,158,11,0.55); color:#fcd34d; font-size:0.62rem; font-weight:800; white-space:nowrap;">${this.escapeHtml(text)}</span>`;
    };
    // Team chip (owner 11/13: "on going i need to see the u10 label etc for
    // players i can't [tell] what age they belong too"): when the event is
    // tagged with more than one team, each player card names his team(s)
    // among them — teams.short_label in the team's colour (rsvps.team_ids).
    const evTeams = new Map((Array.isArray(this.ev.teams) ? this.ev.teams : []).map(t => [Number(t.id), t]));
    const teamChip = (r) => {
      if (evTeams.size < 2 || r.is_coach || !Array.isArray(r.team_ids)) return '';
      return r.team_ids.map(id => evTeams.get(Number(id))).filter(Boolean).map(t => {
        const c = /^#[0-9a-f]{6}$/i.test(t.color || '') ? t.color : '#64748b';
        return `<span style="margin-left:6px; padding:0 6px; border-radius:999px; background:${c}33; border:1px solid ${c};
                 font-size:0.62rem; font-weight:800; white-space:nowrap;">${this.escapeHtml(t.short_label || t.label || t.name)}</span>`;
      }).join('');
    };
    if (!rsvps.length && !inactive.length) {
      if (unplacedOnly) return '';
      return `<div class="ec-box" style="opacity:0.7;">Nobody is on this event's list — tag a team on the calendar event.</div>`;
    }
    const open = !this._isPast(this.ev);
    // remind: No Response cards carry the reminder buttons for whoever may
    // mark the event (the send itself is club admins only, server-side),
    // and only while it can still be answered.
    const canRemind = this.viewer.canRemind() && open;
    // ✉ CONTACT on every card for whoever may mark the event (Game Center's).
    const canContact = this.viewer.canContact();
    const canSet = this.viewer.canAnswerFor() && open;
    // Your own card (owner 2026-11-06: "you should be able to set going or
    // not going for yourself from event center … on the card … and it
    // should show your status"): ✓/✗ for anyone while it's open, a YOU
    // chip and your answer in words.
    const me = (this.att && this.att.me) || 0;
    const isMe = (r) => !!me && Number(r.person_id) === me;
    // …and your kids' cards (guardian_targets, mig 1148: "same with grace").
    const kidIds = new Set((Array.isArray(this.ev.guardian_targets) ? this.ev.guardian_targets : [])
      .filter(c => c && c.person_id && !c.suspension).map(c => Number(c.person_id)));
    const isKid = (r) => !isMe(r) && kidIds.has(Number(r.person_id));
    const cpy = (tier, fb, tokens) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens)) || fb;
    const chipSpan = (text) => `<span style="margin-left:6px; padding:0 6px; border-radius:999px; background:rgba(56,189,248,0.18); border:1px solid rgba(56,189,248,0.6);
               color:#7dd3fc; font-size:0.62rem; font-weight:800; white-space:nowrap;">${this.escapeHtml(text)}</span>`;
    const meChip = (r) => isMe(r) ? chipSpan(cpy('me_chip', 'YOU')) : isKid(r) ? chipSpan(cpy('kid_chip', 'YOUR PLAYER')) : '';
    const meStatus = (r) => {
      if (!isMe(r) && !isKid(r)) return '';
      const name = String(nameOf(r)).split(' ')[0];
      const [tier, fb, color] = isMe(r)
        ? (r.response === 'yes' ? ['me_status_yes', "✓ You're going", '#22c55e']
          : r.response === 'no' ? ['me_status_no', "✗ You're not going", '#ef4444']
          : ['me_status_none', "You haven't answered yet", '#fbbf24'])
        : (r.response === 'yes' ? ['kid_status_yes', `✓ ${name} is going`, '#22c55e']
          : r.response === 'no' ? ['kid_status_no', `✗ ${name} is not going`, '#ef4444']
          : ['kid_status_none', `${name} hasn't answered yet`, '#fbbf24']);
      return `<div style="font-size:0.78rem; font-weight:800; color:${color}; margin-top:6px;">${this.escapeHtml(cpy(tier, fb, { name }))}</div>`;
    };
    // ✓ / ✗ — tap the lit one to clear the answer (DELETE /rsvp).
    const rsvpBtns = (r) => {
      if (!canSet && !(open && (isMe(r) || isKid(r)))) return '';
      const busy = this.saving.has(`rsvp:${r.person_id}`);
      const b = (resp, label, color) => {
        const on = r.response === resp;
        return `<button type="button" class="ec-att" data-ec-rsvp="${resp}" data-person-id="${r.person_id}" data-active="${on ? 1 : 0}"
                  ${busy ? 'disabled' : ''} title="${on ? 'Tap to clear their answer' : (resp === 'yes' ? 'Set Going' : 'Set Not going')}"
                  style="border:1px solid ${color}; background:${on ? color : 'transparent'}; color:${on ? '#fff' : color};">${label}</button>`;
      };
      return `<span style="display:inline-flex; gap:4px;">${b('yes', '✓', '#22c55e')}${b('no', '✗', '#ef4444')}</span>`;
    };
    const card = (r, { remind = false, sides = false, callIn = false } = {}) => {   // callIn: a 💤 card — its 📇 Contact preselects 🎟 Call up (mig 1607)
      const err = this.rsvpNote[r.person_id];
      return this.cardHtml({
        attrs: `data-person-row="${r.person_id}"`,
        sheet: canContact ? r.person_id : null,
        name: `<span style="min-width:0; overflow:hidden; text-overflow:ellipsis;">${this.escapeHtml(nameOf(r))}${this._parentsHtml(r)}</span>${teamChip(r)}${meChip(r)}${chipHtml(r)}`,
        right: r.suspension ? '' : rsvpBtns(r),   // ⛔ mig 1077: no answer to set
        body: `<div style="display:flex; justify-content:space-between; align-items:center; gap:6px; margin-top:6px; flex-wrap:wrap;">
            ${sides ? this._cardSideHtml(r) : '<span></span>'}
            ${this._attendanceCell(r.person_id)}
          </div>
          ${meStatus(r)}
          ${err ? `<div style="font-size:0.72rem; color:#f87171; margin-top:4px;">${this.escapeHtml(err)}</div>` : ''}
          ${window.PersonStanding && this.viewer.eventCardStanding ? PersonStanding.html(r.person_id) : ''}
          ${canContact ? this._contactLineHtml(r, remind && canRemind, callIn) : ''}
          `,
      });
    };
    const grid = (list, opts) => this.cardGridHtml(list.map(r => card(r, opts)));
    // "N present" only once attendance can be taken (event day on).
    const presentAside = (list) => this.att && this._eventDayReached() ? `<span style="color:#22c55e;">${present(list)} present</span>` : '';
    const gc = (label, list) => this._groupContactHtml(`sec:${String(label).replace(/<[^>]*>/g, '')}`, label, list);
    // Coaches sit at the end of the answer section they belong to (owner
    // 11/23 "we need coaches included in players sections at end section.
    // Coaches: xx … x players and x coaches going, x players and x coaches
    // not going etc"): opts.coaches = that section's coaches, drawn under
    // their own small heading after the players; the section's count names
    // both, the player number never includes a coach.
    const countOf = (list, cl) => cl.length ? this.escapeHtml(this._playersAndCoaches(list.length, cl.length)) : list.length;
    const coachTail = (cl, opts = {}) => cl.length
      ? `<div style="font-size:0.74rem; font-weight:800; opacity:0.8; margin:10px 0 4px;">${L('sec_coaches', '🧑‍🏫 Coaches')} (${cl.length})</div>${opts.coachTop || ''}${grid(cl, opts.coachOpts || {})}` : '';
    const bodyOf = (list, cl, opts) => (list.length ? grid(list, opts) : '') + coachTail(cl, opts);
    const section = (label, list, opts = {}) => {
      const cl = opts.coaches || [];
      if (!list.length && !cl.length) return '';
      return this.cardSectionHtml(label, countOf(list, cl), bodyOf(list, cl, opts), { aside: presentAside(list), top: gc(label, list) + (opts.top || '') });
    };
    // Folds keep their open/closed state across the 15s refresh and a
    // reminder's re-render (as Game Center's do).
    const fold = (key, label, list, opts = {}) => {
      const cl = opts.coaches || [];
      if (!list.length && !cl.length) return '';
      // Open unless you closed it (owner 11/19 "dont hide anythng").
      const isOpen = this.folds.has(key) ? this.folds.get(key) : true;
      return this.cardFoldHtml('data-ec-fold', key, isOpen, label, countOf(list, cl), bodyOf(list, cl, opts), { aside: presentAside(list), top: gc(label, list) + (opts.top || '') });
    };

    // A yes from someone over the dues line (dues_eligible=false,
    // migration 416) is kept but counted apart from Going.
    const coaches  = rsvps.filter(r => r && r.is_coach);
    // ⛔ Suspended for this game (mig 1077): own section, out of Going /
    // No response / Remind all.
    const suspended = rsvps.filter(r => r && !r.is_coach && r.suspension);
    const players  = rsvps.filter(r => r && !r.is_coach && !r.suspension);
    const goingAll = players.filter(r => r.response === 'yes');
    const going    = goingAll.filter(r => r.dues_eligible !== false);
    // 🩹 An open injury answers for them (mig 510, as on #my): no answer of
    // their own → the Injured group, never No response, so Remind all
    // skips them (mig 984).  An explicit answer still wins the grouping.
    const unanswered = players.filter(r => r.response !== 'yes' && r.response !== 'no');
    const injured  = unanswered.filter(r => r.injury);
    // 👋 Not chasing (mig 1520, owner 11/19): never answered an RSVP (#teams
    // NEEDS ONBOARD) → own closed fold, out of No response and Remind all
    // (the server skips them too).  The first answer brings them back.
    const notChasing = unanswered.filter(r => !r.injury && EventScreen.notChasing(r));
    const noResp   = unanswered.filter(r => !r.injury && !EventScreen.notChasing(r));
    const cp = (tier, tokens) => (window.MessageCopy && MessageCopy.block('event_center', tier, tokens)) || '';
    const L = (tier, fb) => this.escapeHtml(cp(tier) || fb);

    // ✓ Mark all present (mig 1239; owner 11/11: "then i can deselect the
    // absent"): from the event's day on, every Going player with no mark
    // yet → Present in one tap; the coach then taps A on whoever didn't show.
    const unmarked = going.filter(r => !(this.att && this.att.roster.get(r.person_id) || {}).status);
    const markAllBar = this.att && this.viewer.canMark() && this._eventDayReached() && unmarked.length
      ? `<div style="display:flex; gap:8px; align-items:center; flex-wrap:wrap; margin:0 0 6px;">
          <button type="button" class="ec-send" data-ec-mark-all="${unmarked.map(r => r.person_id).join(',')}"
                  ${this.saving.has('att:all') ? 'disabled' : ''} style="background:#22c55e;">${this.escapeHtml(cp('mark_all_present', { n: unmarked.length }) || `✓ Mark all ${unmarked.length} present`)}</button>
          <span style="font-size:0.72rem; opacity:0.75;">${this.escapeHtml(cp('mark_all_present_note') || "then tap A on whoever didn't show")}</span>
        </div>` : '';
    // Over the Going cards: whatever the kind adds (a practice's groups).
    const groupsTop = markAllBar + this._goingTopHtml(going);
    const remindBarHtml = (label, note, role) => `<div style="display:flex; gap:6px; align-items:center; flex-wrap:wrap; margin:0 0 6px;">
        <span style="font-size:0.78rem; font-weight:700;">${this.escapeHtml(label)}</span>
        <button type="button" class="ec-send" data-ec-remind-all="sms" data-ec-remind-role="${role}" style="background:#38bdf8;">💬</button>
        <button type="button" class="ec-send" data-ec-remind-all="email" data-ec-remind-role="${role}" style="background:#38bdf8;">✉</button>
        ${note ? `<span style="font-size:0.72rem; flex-basis:100%;">${note}</span>` : ''}
        <span style="font-size:0.7rem; opacity:0.7; flex-basis:100%;">${this.escapeHtml(this._relayUsable()
          ? (cp('text_via_relay', { device: this.relay.device.name || 'FH Texter', today: this.relay.today, cap: this.relay.cap })
             || `💬 on a card texts from ${this.relay.device.name || 'FH Texter'} (${this.relay.today}/${this.relay.cap} today)`)
          : (cp('text_via_app') || '💬 on a card opens your texting app'))}</span>
      </div>`;
    const remindBar = canRemind && noResp.length
      ? remindBarHtml(cp('remind_group', { n: noResp.length }) || `📣 Remind all ${noResp.length} who haven't answered`, this.groupNote, 'player') : '';

    // A game (mig 1284): Going players with no Starter / Bench / Alt yet
    // open at the very top, each card carrying the numbers / Bench / Alt;
    // the placed ones fold under Starters / Bench / Alt.
    const roll = this._rollUp();
    const split = this._goingSplit(going);
    const unplacedHtml = () => split.unplaced.length
      ? `<div style="border:2px solid #f59e0b; border-radius:10px; padding:4px 10px 10px; margin:0 0 var(--space-3); background:rgba(245,158,11,0.08);">
          ${section(L('sec_unplaced', '⚠️ Going · Not placed yet'), split.unplaced, { sides: true,
            top: `<div style="font-size:0.75rem; opacity:0.8; margin:0 0 6px;">${L('sec_unplaced_note', 'Tap a number to start them, or Bench / Alt')}</div>` })}
        </div>`
      : (going.length ? `<div style="font-size:0.8rem; font-weight:700; color:#22c55e; margin:0 0 var(--space-2);">${L('sec_all_placed', '✅ Every Going player is placed')}</div>` : '');

    // Coaches by answer, for the tail of each section (viewer.eventSection
    // 'coaches'); the unanswered ones carry their own Remind all bar.
    const showCoaches = this.viewer.eventSection('coaches');
    const coachesBy = (test) => showCoaches ? coaches.filter(test) : [];
    const coachGoing  = coachesBy(r => r.response === 'yes');
    const coachNo     = coachesBy(r => r.response === 'no');
    const coachNoResp = coachesBy(r => r.response !== 'yes' && r.response !== 'no');
    const coachRemindBar = canRemind && coachNoResp.length
      ? remindBarHtml(cp('remind_group_coaches', { n: coachNoResp.length }) || `📣 Remind all ${coachNoResp.length} coaches who haven't answered`, this.coachGroupNote, 'coach') : '';
    // ✅ Present tally (owner 11/16: "it should show total present on
    // calendar regardless if they set going … 3 present going, 2 present no
    // response, 5 total"): everyone marked Present / Late, whatever they
    // answered, split by their answer; coaches counted apart (never in the
    // player total). From the event's day on, like the per-section counts.
    const presentTally = () => {
      if (!this.att || !this._eventDayReached()) return '';
      const isP = (id) => { const e = this.att.roster.get(id); return !!e && (e.status === 'present' || e.status === 'late'); };
      const seen = new Set(), parts = [];
      const part = (tier, fb, list) => {
        const n = list.filter(r => !seen.has(r.person_id) && isP(r.person_id)).length;
        list.forEach(r => seen.add(r.person_id));
        if (n) parts.push(cp(tier, { n }) || fb.replace('{n}', n));
      };
      part('present_going', '{n} going', going.filter(r => !r.is_callup));
      part('present_invited', '{n} invited', going.filter(r => r.is_callup));
      part('present_noresp', '{n} no response', noResp);
      part('present_notgoing', '{n} said not going', players.filter(r => r.response === 'no'));
      part('present_injured', '{n} injured', injured);
      part('present_ineligible', '{n} ineligible (dues)', goingAll.filter(r => r.dues_eligible === false));
      part('present_other', '{n} other', [...suspended, ...inactive]);
      const coachN = coaches.filter(r => isP(r.person_id)).length; coaches.forEach(r => seen.add(r.person_id));
      // marked present but not on this event's list at all
      let off = 0; for (const [id, e] of this.att.roster) if (!seen.has(id) && (e.status === 'present' || e.status === 'late')) off++;
      if (off) parts.push(cp('present_offlist', { n: off }) || `${off} not on the list`);
      const total = parts.length ? [...this.att.roster.entries()].filter(([id, e]) => (e.status === 'present' || e.status === 'late') && !coaches.some(c => c.person_id === id)).length : 0;
      const coachTxt = coachN ? ` <span style="opacity:0.8;">${this.escapeHtml(cp('present_coaches', { n: coachN }) || `+ ${coachN} coach${coachN === 1 ? '' : 'es'}`)}</span>` : '';
      return `<div style="display:flex; flex-wrap:wrap; gap:6px 10px; align-items:baseline; padding:8px 12px; margin:0 0 var(--space-3); border:1px solid #22c55e; border-radius:10px; background:rgba(34,197,94,0.08);">
          <span style="font-weight:800; color:#22c55e;">${this.escapeHtml(cp('present_total', { n: total }) || `✅ ${total} present`)}</span>
          ${parts.length ? `<span style="font-size:0.85rem;">${this.escapeHtml(parts.join(' · '))}</span>` : ''}${coachTxt}
        </div>`;
    };
    if (unplacedOnly) return split ? unplacedHtml() : '';
    // 📇 Everyone on the list (players; coaches have their own) at the top.
    const everyone = this._groupContactHtml('all', L('group_all', '👥 Everyone'), [...players, ...suspended, ...inactive]);
    // 🪑 Reserves (mig 1530, men): Reserve rows (ev.inactive standby) + Regulars
    // who never answered — one fold with 📣 Ask Reserves (your own app, BCC).
    // Only the unanswered: a Reserve's ✗ goes to Not going (owner 11/19).
    const reserves = inactive.filter(r => r && r.standby && r.response !== 'no');
    const inactiveOnly = inactive.filter(r => !(r && r.standby));
    // Never answered = 🪑 Reserves on every team (owner 11/20 "there should be no inactive right? isn't it all reserves now for all teams?").
    const reservesExtra = notChasing;
    // Which people sections this viewer gets (lib/viewer.js eventSection).
    const V = (key) => this.viewer.eventSection(key);
    return `
      ${everyone ? `<div style="margin:0 0 var(--space-2);"><div style="font-size:0.74rem; font-weight:800; opacity:0.8; margin:0 0 4px;">${L('group_all', '👥 Everyone')}</div>${everyone}</div>` : ''}
      ${presentTally()}
      ${split ? unplacedHtml() : ''}
      ${split ? markAllBar + split.groups.map(g => fold(g.key, g.label, g.list, { sides: true })).join('') + coachTail(coachGoing) : `
      ${V('going') ? (roll ? fold.bind(null, 'going') : section)(L('sec_going', '✓ Going'), going.filter(r => !r.is_callup), { sides: true, top: groupsTop, coaches: coachGoing }) : ''}
      ${V('invited') ? (roll ? fold.bind(null, 'invited') : section)(L('sec_invited', '🎟 Invited · Available'), going.filter(r => r.is_callup), { sides: true }) : ''}`}
      ${V('ineligible') ? (roll ? fold.bind(null, 'ineligible') : section)(L('sec_ineligible', '⛔ Said going · Ineligible (dues)'), goingAll.filter(r => r.dues_eligible === false)) : ''}
      ${V('noresponse') ? fold('noresponse', L('sec_noresp', '– No response'), noResp, { remind: true, top: remindBar, coaches: coachNoResp, coachTop: coachRemindBar, coachOpts: { remind: true } }) : ''}
      ${V('notgoing') ? fold('notgoing', L('sec_notgoing', '✗ Not going'), players.filter(r => r.response === 'no').concat(this._reservesSaidNo()), { coaches: coachNo }) : ''}
      ${V('injured') ? fold('injured', L('sec_injured', '🩹 Injured'), injured) : ''}
      ${V('inactive') && (reserves.length || reservesExtra.length) ? fold('reserves', L('sec_standby', '🪑 Reserves'), reserves.concat(reservesExtra),
          { top: this._groupContactHtml('reserves', L('ask_standby_label', '📣 Ask Reserves'), reserves.filter(r => !r.response).concat(reservesExtra)) }) : ''}
      ${V('inactive') ? fold('inactive', L('sec_inactive', '💤 Inactive'), inactiveOnly, { callIn: true }) : ''}
      ${V('suspended') ? fold('suspended', this.escapeHtml((window.MessageCopy && MessageCopy.block('suspended', 'section')) || '⛔ Suspended'), suspended) : ''}`;
  }

  // Open invites with their answer and a withdraw, then everyone who COULD
  // be invited — youth club-pass call-ups, or the section's other squads —
  // grouped by the squad they come from (fh_event_invites, migration 355).
  _invitesHtml() {
    const data = this.invites;
    if (!data) return `<div class="ec-box" style="opacity:0.6;">Loading…</div>`;
    if (data.error) return `<div class="ec-box" style="color:#fca5a5;">${this.escapeHtml(data.error)}</div>`;
    const nm = (r) => `${r.first_name || ''} ${r.last_name || ''}`.trim() || 'Unknown';
    const answers = { yes: ['Available', '#22c55e'], no: ['Not available', '#f87171'], maybe: ['Maybe', '#fbbf24'] };
    const answerChip = (resp) => {
      const [label, color] = answers[resp] || ['No response', 'inherit'];
      return `<span style="font-size:0.72rem; font-weight:700; color:${color}; ${answers[resp] ? '' : 'opacity:0.5;'}">${label}</span>`;
    };
    // One 📇 Contact per row (mig 1068): the call-up preselected; sending
    // it creates the invite.  No other send buttons here.
    const contactBtn = (r, resend) => SectionContact.callupButton(this, this.ev.fh_event_id, r, {
      section: this.ev && this.ev.category, resend,
      onSent: () => Promise.all([this._loadInvites(), this._loadEvent(this.ev.fh_event_id)]),
    });

    const invited = data.invites.map(r => `<div class="ec-row">
        <span>${this.escapeHtml(nm(r))}${r.from_team ? `<span style="font-size:0.72rem; opacity:0.6;"> · ${this.escapeHtml(r.from_team)}</span>` : ''}</span>
        <span style="display:inline-flex; align-items:center; gap:8px;">
          ${answerChip(r.response)}
          ${contactBtn(r, true)}
          <button type="button" data-ec-revoke="${r.person_id}" ${this.saving.has(`inv:${r.person_id}`) ? 'disabled' : ''}
                  title="Withdraw this invite — the event disappears for them again"
                  style="font-size:0.72rem; font-weight:700; color:#fca5a5; background:transparent;
                         border:1px solid rgba(248,113,113,0.5); padding:2px 8px; border-radius:999px; cursor:pointer;">✕</button>
        </span>
      </div>`).join('');

    const byTeam = new Map();
    for (const c of data.candidates) {
      const k = c.from_team || 'Other';
      if (!byTeam.has(k)) byTeam.set(k, []);
      byTeam.get(k).push(c);
    }
    const candidates = [...byTeam.entries()].map(([team, list]) => `
      <div class="ec-h" style="margin-top:var(--space-2); opacity:0.55;">${this.escapeHtml(team)} (${list.length})</div>
      ${list.map(c => `<div class="ec-row">
          <span>${this.escapeHtml(nm(c))}${c.single_age ? `<span style="font-size:0.72rem; opacity:0.6;"> · U${this.escapeHtml(String(c.single_age))}</span>` : ''}</span>
          ${contactBtn(c, false)}
        </div>`).join('')}`).join('');

    return `
      <div style="font-size:0.8rem; opacity:0.75; margin-bottom:var(--space-2);">
        An invited player (or their parent) sees this event on their page, gets a Go/No, and shows up under
        Who's Coming. Nobody else outside the squad can see it.
      </div>
      <div class="ec-box">
        <div class="ec-h">Invited (${data.invites.length})</div>
        ${data.invites.length ? invited : `<div style="font-size:0.85rem; opacity:0.55;">Nobody yet.</div>`}
      </div>
      <div class="ec-box">
        <div class="ec-h">Can be invited (${data.candidates.length})</div>
        ${data.candidates.length ? candidates
          : `<div style="font-size:0.85rem; opacity:0.55;">Nobody eligible — everyone age-eligible in the program is rostered or already invited.</div>`}
      </div>`;
  }
}

window.EventScreen = EventScreen;
