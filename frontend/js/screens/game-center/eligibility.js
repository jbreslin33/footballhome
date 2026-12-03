// ✅ Eligibility — dues flags, starter criteria, RSVP timing, the player's own eligibility box (migs 416, 562)
//
// Part of GameCenterScreen (screens/game-center.js), split into its own file
// 2026-11-16 (owner: "practice and games should be consistent interface and
// extend from same base class") so the game child of EventScreen stays slim:
// these methods are copied onto GameCenterScreen's prototype by Mixin.into
// (lib/mixin.js) — `this` is the screen, exactly as before the move.

class GameCenterEligibility {
  // Not eligible on dues (migration 416): the roster row's duesEligible.
  // Shown, not hidden, so the coach knows why a player is out.  Copy:
  // message_templates my_dues/lineup_flag.
  _duesFlag(p) {
    if (!p || !window.MessageCopy) return '';
    if (p.duesEligible === false) {
      const text = MessageCopy.block('my_dues', 'lineup_flag');
      if (!text) return '';
      return `<span style="font-size:0.62rem; font-weight:800; padding:1px 6px; border-radius:999px; border:1px solid #ef4444; color:#fca5a5; background:rgba(239,68,68,0.18); white-space:nowrap;">⛔ ${this.escapeHtml(text)}</span>`;
    }
    // Dues alternate (mig 613): amber, never a ban.  The server only sets
    // the flag on rows the viewer may see (coach: all; player: their own),
    // so this never shows on a teammate's card.
    if (this.stats.get(Number(p.id))?.duesAlternate) {
      const text = MessageCopy.block('my_dues', 'alternate_chip');
      if (!text) return '';
      // Coaches: tap the chip → contact sheet on the dues note (mig 687).
      const pid = this.isCoach ? this._personIdFor(p.id) : null;
      return `<span ${pid ? `data-gc-dues-note="${pid}" role="button" title="${this.escapeHtml(this._cm('what_dues'))}" ` : ''}style="${pid ? 'cursor:pointer; ' : ''}font-size:0.62rem; font-weight:800; padding:1px 6px; border-radius:999px; border:1px solid #f59e0b; color:#fcd34d; background:rgba(245,158,11,0.15); white-space:nowrap;">💰 ${this.escapeHtml(text)}</span>`;
    }
    return '';
  }

  _rsvpStatusPill(playerId) {
    const RSVP_PILL = {
      yes:   { label: 'Going',     bg: '#166534', fg: '#bbf7d0' },
      no:    { label: 'Not Going', bg: '#7f1d1d', fg: '#fecaca' },
      maybe: { label: 'Maybe',     bg: '#78350f', fg: '#fde68a' },
      coaching: { label: (window.MessageCopy && MessageCopy.block('my_role', 'choice_coach')) || 'Coaching only', bg: '#1e3a8a', fg: '#bfdbfe' },
    };
    const rsvp = this.stats.get(playerId)?.gameRsvp;
    const v = RSVP_PILL[rsvp] || { label: 'No RSVP', bg: '#374151', fg: '#d1d5db' };
    return `<span title="RSVP for this game" style="font-size:0.6rem; font-weight:700; padding:1px 6px; border-radius:999px; background:${v.bg}; color:${v.fg}; white-space:nowrap;">${v.label}</span>`;
  }

  // What a player reads under the Starters & Bench card: the "not
  // published" notice while no starter is set (byZone.starter.length is
  // the only signal — there is no publish flag), otherwise the
  // alternates, who are not part of the post and so not on the card.
  // Alphabetical by last name, "so no one gets mad" (owner directive).
  // ── Starter eligibility (migration 456) ───────────────────────────────
  // What a player reads at the top of their Game Center: an eligible /
  // not-yet pill, the practices that count for this game (the last N, or
  // the weekday-game extended window), and the ones still ahead with Going
  // / Out buttons so they can fix it right here (owner 2026-09-26: "show
  // pill if player is eligible or not. and show available practices for
  // them to get there … allow them to rsvp to the practice in game center
  // to remedy it").  Every sentence is a message_templates row, kind
  // 'eligibility'.
  _eligCopy(tier, tokens = {}) {
    return window.MessageCopy ? MessageCopy.block('eligibility', tier, tokens) : '';
  }

  // 💰 Dues alternate strip right above the lineup graphic (owner
  // 2026-10-20: "in the lineup graphic like right above it or across it").
  // myPlayerId keys the viewer's OWN stats row — the only non-coach row the
  // server ever flags — so the strip renders for the delinquent player
  // alone, never on a teammate's screen.
  _duesAlternateStripHtml() {
    const s = this.myPlayerId != null ? this.stats.get(this.myPlayerId) : null;
    if (!s || !s.duesAlternate || !window.MessageCopy) return '';
    const amount = s.duesBalanceUsd != null ? `$${Number(s.duesBalanceUsd).toFixed(2)}` : '';
    const text = MessageCopy.block('my_dues', 'alternate_game', { amount });
    if (!text) return '';
    return `<div style="max-width:540px; margin:0 auto 8px; padding:7px 10px; border-radius:8px; border:1px solid rgba(245,158,11,0.6);
                 background:rgba(245,158,11,0.15); color:#fcd34d; font-size:0.72rem; font-weight:700; line-height:1.35;">💰 ${this.escapeHtml(text)}</div>`;
  }

  // Dues alternate (mig 613): the PRIVATE warning on the player's own
  // eligibility card — the owner's "warn them … right on the game".  Only
  // the viewer's own stats row ever carries duesAlternate (server-side),
  // so no teammate reads it.  Copy my_dues/alternate_game, {amount}.
  _duesAlternateBox(s, box) {
    if (!s || !s.duesAlternate || !window.MessageCopy) return '';
    const amount = s.duesBalanceUsd != null ? `$${Number(s.duesBalanceUsd).toFixed(2)}` : '';
    const text = MessageCopy.block('my_dues', 'alternate_game', { amount });
    if (!text) return '';
    return box(MessageCopy.block('my_dues', 'alternate_heading') || '',
      `<div style="font-size:0.78rem; font-weight:600; color:#fcd34d; display:flex; gap:8px; align-items:flex-start;">
         <span style="flex:0 0 auto;">💰</span><span>${this.escapeHtml(text)}</span>
       </div>`);
  }

  // Practice Criteria state for one stats row (mig 457/458): green = met
  // (exceeding when over the minimum, "projected to exceed" when met with
  // more Going ahead), yellow = projected to meet from Going RSVPs, red =
  // short.  The state name is the copy tier suffix: pill_<state> on the
  // viewer's card, row_<state> on the roster list.
  _criteriaState(s) {
    const needed    = s.needed != null ? Number(s.needed) : 2;
    const attended  = Number(s.practicesAttended || 0);
    const projected = Number(s.practicesProjected || 0);
    const remaining = Math.max(0, needed - attended);
    const future    = Array.isArray(s.practices) ? s.practices.filter(p => p.future) : [];
    const GREEN = ['#166534', '#bbf7d0'], YELLOW = ['#854d0e', '#fef08a'], RED = ['#7f1d1d', '#fecaca'];
    let state, colour;
    if (attended > needed)                       { state = 'exceeding';           colour = GREEN; }
    else if (attended === needed && projected)   { state = 'exceeding_projected'; colour = GREEN; }
    else if (attended >= needed)                 { state = 'met';                 colour = GREEN; }
    else if (attended + projected >= needed)     { state = 'projected';           colour = YELLOW; }
    else if (future.length)                      { state = 'needs';               colour = RED; }
    else                                         { state = 'not_met';             colour = RED; }
    const tokens = {
      attended: String(attended), needed: String(needed), remaining: String(remaining),
      plural: remaining === 1 ? '' : 's', projected: String(projected),
      lookback: String(s.lookback != null ? s.lookback : (this.eligibilityPolicy && this.eligibilityPolicy.lookback) || 5),
      // Week rule (mig 562): only the game week's typical practice days
      // count, and the bar drops one per day that didn't happen.
      typical: String(s.typicalDays != null ? s.typicalDays : 5),
      held: String(s.heldDays != null ? s.heldDays : ''),
      missed: String(s.missedDays != null ? s.missedDays : 0),
      base: String(s.baseNeeded != null ? s.baseNeeded : needed),
    };
    // Chances (owner 11/18 "1 of 5"): every DAY in the week's window — the
    // held practice days plus a day that isn't "held" but still counts when
    // attended (barn night, mig 1497).  extra = those non-held days, named
    // by their kind when it's clear which ones they are.
    const days = new Map();
    for (const p of (Array.isArray(s.practices) ? s.practices : [])) {
      const at = p.startsAt ? new Date(p.startsAt) : null;
      if (!at || isNaN(at)) continue;
      const day = at.toLocaleDateString('en-CA', { timeZone: 'America/New_York' });
      if (!days.has(day)) days.set(day, new Set());
      days.get(day).add(String(p.kind || 'practice'));
    }
    const chances = s.weekMode ? days.size : Number(s.windowTotal || days.size);
    const held = s.heldDays != null ? Number(s.heldDays) : chances;
    const extra = Math.max(0, chances - held);
    const extraKinds = new Set();
    let extraDays = 0;
    for (const kinds of days.values()) {
      const odd = [...kinds].filter(k => k !== 'practice');
      if (odd.length) { extraDays++; odd.forEach(k => extraKinds.add(k)); }
    }
    tokens.chances = String(chances);
    tokens.extra = String(extra);
    tokens.extra_label = extra && extraDays === extra && extraKinds.size ? [...extraKinds].join(' + ') : `${extra} more`;
    tokens.left_needed = String(Math.max(0, needed - attended));
    return { state, colour, tokens, needed, attended, projected, remaining, future };
  }

  // Game RSVP Criteria for one stats row (mig 507): the game's own RSVP
  // had to be in by its deadline to start — on_time = answered in time (a
  // later change keeps it), pending = not answered, deadline still ahead,
  // late = missed it.  null when no deadline applies to this game or
  // player.  The state is the copy tier suffix: rsvp_pill_<state> /
  // rsvp_row_<state>.
  _rsvpTimingState(s) {
    // pending is red, not yellow: with no answer in, the player is
    // projected NOT eligible (owner 2026-10-01: "i want it clear also even
    // now that a player has no rsvp and thus is projected to be ineligible").
    const COLOURS = { on_time: ['#166534', '#bbf7d0'], pending: ['#7f1d1d', '#fecaca'], late: ['#7f1d1d', '#fecaca'] };
    if (!s || !COLOURS[s.rsvpTiming]) return null;
    const DOW = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
    const d = s.rsvpDeadlineDay ? new Date(s.rsvpDeadlineDay + 'T12:00:00') : null;
    const day = d && !isNaN(d) ? `${DOW[d.getDay()]} ${d.getMonth() + 1}/${d.getDate()}` : '';
    return { state: s.rsvpTiming, colour: COLOURS[s.rsvpTiming], tokens: { day } };
  }

  // Both criteria rolled into one verdict for the card's header (owner
  // 2026-10-01: "eligibility at top as header"): eligible, projected
  // (yellow — on track if they attend what they said Going to), projected
  // NOT (red — something is still missing but can be fixed), not eligible
  // (red — a criterion can no longer be met).  Copy tier: overall_<state>.
  _overallEligibility(st, rt) {
    const GREEN = ['#166534', '#bbf7d0'], YELLOW = ['#854d0e', '#fef08a'], RED = ['#7f1d1d', '#fecaca'];
    const rsvp = rt ? rt.state : 'on_time';
    const practiceMet = st.attended >= st.needed;
    if (rsvp === 'late' || st.state === 'not_met') return { state: 'not_eligible', colour: RED };
    if (rsvp === 'pending' || st.state === 'needs') return { state: 'projected_not', colour: RED };
    if (practiceMet) return { state: 'eligible', colour: GREEN };
    return { state: 'projected', colour: YELLOW };
  }

  // A player's name marked with that verdict wherever Game Center prints
  // it (owner 2026-10-06: "color names with eligiblity on game center.
  // green if eligible. yellow if projected and red if not projected"):
  // green = criteria met, yellow = projected to meet them, red =
  // projected not to / not eligible.  The name's text takes the colour.
  // On the pitch green letters would vanish into the grass, so there each
  // letter is outlined in white — no box round the name (owner, of
  // highlight boxes: "yikes that looks ugly ... met is green with white
  // border. projected to meet is yellow. projected to not meet is red ...
  // i mean border around each letter not a 'card'").  Red is outlined the
  // same way, being as hard to read on grass; yellow needs none.  ''
  // where there is no verdict — no stats row, or a game everyone plays in.
  _eligVerdict(playerId) {
    if (this.everyonePlays || !this.stats) return null;
    const s = this.stats.get(Number(playerId));
    if (!s) return null;
    return this._overallEligibility(this._criteriaState(s), this._rsvpTimingState(s)).state;
  }

  // The live graphic's names shimmer (owner 11/5: "make the names shimmer
  // on graphic for starters and bench"): a light band sweeps across each
  // name in its eligibility colour (white when there is no verdict).  Only
  // the on-screen card — the html2canvas export draws plain names (live =
  // false), since background-clip:text doesn't survive the capture.
  // Always white since 11/12: the A:/P: + Dues: notes under each name carry
  // the colour now (owner: "now we don't need to color code names right?").
  _cardNameStyle(playerId, { onPitch = false } = {}) {
    GameCenterScreen._shimmerCss();
    const base = '#ffffff';
    const glow = onPitch ? 'filter:drop-shadow(0 0 1px rgba(0,0,0,0.85));' : '';
    return `background-image:linear-gradient(100deg, ${base} 0%, ${base} 40%, #ffffff 50%, ${base} 60%, ${base} 100%);`
      + 'background-size:250% 100%;-webkit-background-clip:text;background-clip:text;'
      + `-webkit-text-fill-color:transparent;color:${base};animation:fhNameShimmer 2.8s linear infinite;${glow}`;
  }

  static _shimmerCss() {
    if (document.getElementById('fh-name-shimmer-css')) return;
    const st = document.createElement('style');
    st.id = 'fh-name-shimmer-css';
    st.textContent = '@keyframes fhNameShimmer{0%{background-position:100% 0}100%{background-position:0% 0}}'
      + '@media (prefers-reduced-motion: reduce){[style*="fhNameShimmer"]{animation:none!important}}';
    document.head.appendChild(st);
  }

  _eligNameStyle(playerId, { onPitch = false } = {}) {
    const v = this._eligVerdict(playerId);
    if (!v) return '';
    const tone = v === 'eligible' ? 'green' : v === 'projected' ? 'yellow' : 'red';
    // Eligible = bright yellow, no edge (owner 11/5, after white / blue /
    // gold tries: "make names brighter yellow and no border").  Projected
    // names are the duller #facc15; red still warns.
    if (tone === 'green') return 'color:#ffea00;';
    if (onPitch) {
      // text-shadow all round rather than -webkit-text-stroke, which eats
      // into letters this small.
      const outline = 'text-shadow:-1px -1px 0 #fff,1px -1px 0 #fff,-1px 1px 0 #fff,1px 1px 0 #fff,0 -1px 0 #fff,0 1px 0 #fff,-1px 0 0 #fff,1px 0 0 #fff;';
      return { green: `color:#22c55e;${outline}`, yellow: 'color:#facc15;', red: `color:#b91c1c;${outline}` }[tone];
    }
    return `color:${{ green: '#4ade80', yellow: '#facc15', red: '#f87171' }[tone]};`;
  }

  // A:1 P:1 / Dues:52 under each name on the on-screen lineup graphic (owner
  // 2026-11-12: "show on players number of practices made and projected …
  // everyone can see in lineup graphic (not for insta though) also for me i
  // need to know dues owed. dues:0, dues:52" / "only admin see dues").
  //   A:1 P:1 — practices Attended + Projected (said Going to); the total
  //             is read off them (owner: "A:1,P:1 its inferred 2") — everyone;
  //             not in an everyone-plays game, which has no criterion
  //   Dues:52 — dues owed (club admins only: PersonStanding is admin-gated
  //              by /api/payments/standing, and the role check hides it from
  //              view-as and the #my door too)
  // The post never carries it — only the live card (live = true) asks.
  // Words: eligibility tiers lineup_note_practice / lineup_note_dues (mig 1299).
  _weekGameBits(playerId) {
    const games = (this.weekGames || {})[String(playerId)];
    if (!Array.isArray(games) || games.length < 2) return [];
    GameCenterEligibility._blinkCss();
    const starts = games.filter(g => g.role === 'start').length;
    const red = starts >= 2;
    // Only the OTHER games on this card (owner 12/02 "obvoisly we don't neeed
    // apsl flags on apsl and liga 1 flags on liga grphic"); red still weighs
    // this game's role too.
    const out = games.filter(g => !g.this).map(g => {
      const text = this._eligCopy(g.role === 'start' ? 'lineup_note_week_start' : 'lineup_note_week_bench', { team: g.label })
        || `${g.label} ${g.role}`;
      return red
        ? `<span class="fh-blink-red" style="color:#fff;background:#dc2626;border-radius:4px;padding:0 4px;">${this.escapeHtml(text)}</span>`
        : `<span style="color:#4ade80;">${this.escapeHtml(text)}</span>`;
    });
    for (const g of games.filter(x => x.overlap)) {
      const hhmm = g.time ? new Date(`2000-01-01T${g.time}`).toLocaleTimeString('en-US', { hour: 'numeric', minute: '2-digit' }) : '';
      const text = this._eligCopy('lineup_note_week_clash', { team: g.label, time: hhmm }) || `CLASH ${g.label} ${hhmm}`;
      out.push(`<span class="fh-blink-red" style="flex-basis:100%;color:#fff;background:#b91c1c;border:2px solid #fecaca;border-radius:5px;padding:1px 6px;font-size:13px;font-weight:900;letter-spacing:0.5px;">🔴 ${this.escapeHtml(text)}</span>`);
    }
    return out;
  }

  // One shared keyframe for the blinking warnings (added to <head> once).
  static _blinkCss() {
    if (document.getElementById('fh-blink-red-css')) return;
    const st = document.createElement('style');
    st.id = 'fh-blink-red-css';
    st.textContent = '@keyframes fhBlinkRed{0%,100%{opacity:1}50%{opacity:0.25}}.fh-blink-red{animation:fhBlinkRed 1s ease-in-out infinite;}';
    document.head.appendChild(st);
  }

  // ⛔ Not On Roster, blinking red like the week-games CLASH (owner 12/03
  // "we need not on roster in graphic or text version of starters_bench to
  // flash like the conflict if your starting on liga 1 and apsl").  Same
  // chip on the card graphic (_lineupNote) and the 📝 Text view card name.
  _notOnRosterFlag(playerId) {
    const rp = (this.roster || []).find(r => Number(r.id) === Number(playerId));
    if (!rp || !rp.notOnRoster) return '';
    GameCenterEligibility._blinkCss();
    const text = this._eligCopy('lineup_note_not_on_roster') || '⛔ Not On Roster';
    return `<span class="fh-blink-red" style="color:#fff;background:#dc2626;border-radius:4px;padding:0 4px;font-weight:800;white-space:nowrap;">${this.escapeHtml(text)}</span>`;
  }

  // ⬇ Call-down flag (owner 12/03 "for call down we can just put a flag
  // too. then if there are 3 call downs total in starters + bench we would
  // flash them all").  Over the league's cap (cap row max, mig 616/617 — 2
  // for APSL → Liga 1) every call-down in starters + bench blinks red;
  // under it, a steady yellow flag.  skipPlain: the text card's invite chip
  // already says "Call Down", so only the blinking one is added there.
  _callDownFlag(playerId, { skipPlain = false } = {}) {
    if (!this._callDownFrom || this._callDownFrom(playerId) == null) return '';
    const text = this._eligCopy('lineup_note_calldown') || '⬇ call-down';
    const over = (this._callDownTally ? this._callDownTally() : [])
      .some(t => t.ids.length > Number(t.cap.max) && t.ids.some(id => Number(id) === Number(playerId)));
    if (over) {
      GameCenterEligibility._blinkCss();
      return `<span class="fh-blink-red" style="color:#fff;background:#dc2626;border-radius:4px;padding:0 4px;font-weight:800;white-space:nowrap;">${this.escapeHtml(text)}</span>`;
    }
    return skipPlain ? '' : `<span style="color:#f5d442;font-weight:700;white-space:nowrap;">${this.escapeHtml(text)}</span>`;
  }

  _lineupNote(playerId) {
    const bits = [];
    // Under every name for every viewer (owner 11/18 "if we can show
    // everyone else to the player then that is optimal, even if we need to
    // make graphic bigger" — the live card grows to fit its notes).  A
    // men's game adds the practice week (MensGameScreen); admins also get
    // Dues: below.
    // Men's games add the practice week first (MensGameScreen._practiceNoteBits).
    bits.push(...this._practiceNoteBits(playerId));
    // ⚠ His games this week (mig 5302; owner 12/02 "they should show apsl
    // bench, apsl start, liga 1 bench, liga 1 start. on their card" · "if apsl
    // start and they are liga 1 start both are red. if apsl start and liga 1
    // bench it can be green" · "they should flash blink red").  Starting two →
    // every tag blinks red; one start + bench → green; games overlapping in
    // time → a bigger blinking CLASH.  Live card only (notes are never drawn
    // on the Instagram post).
    bits.push(...this._weekGameBits(playerId));
    // ⬇ call-down (mig 1527, owner 11/19 "flag them as call downs"): On
    // Roster only for APSL — counts toward the league's 2 per game.
    // ⛔ Not On Roster (mig 1528, owner 11/19 "if your not on roster then it
    // should show a flag on your card"): a flag, whatever his group.
    const nor = this._notOnRosterFlag(playerId);
    if (nor) bits.push(nor);
    const cd = this._callDownFlag(playerId);
    if (cd) bits.push(cd);
    // Money = Viewer.eventFinancial (AdminViewer only — owner 11/18 "the same except for financial data").
    // This event's viewer, so 👀 See as coach / player hides it too.
    const d = this.viewer && this.viewer.eventFinancial && window.PersonStanding && PersonStanding.dues
      ? PersonStanding.dues(this._personIdFor(playerId)) : null;
    if (d && d.free_reason === 'volunteer') {
      // 🙋 a volunteer owes no dues — say so (mig 1534), not Dues:0.
      bits.push(`<span style="color:#cbd5e1;">${this.escapeHtml(this._eligCopy('lineup_note_volunteer') || 'Vol')}</span>`);
    } else if (d) {
      const owed = d.free_reason || !d.member ? 0 : Math.max(0, Math.round(Number(d.balance) || 0));
      const amount = String(owed);
      const text = this._eligCopy('lineup_note_dues', { amount }) || `Dues:${amount}`;
      // Green under one month's dues, red at a month or more (owner
      // 2026-11-12: "green if under 35 … red if 35 or more"); the rate is
      // the dues_policies row (MessageCopy.duesPolicy), never a literal.
      const rate = Number(window.MessageCopy && MessageCopy.duesPolicy && MessageCopy.duesPolicy.monthlyDuesUsd);
      const behind = rate > 0 ? owed >= rate : owed > 0;
      bits.push(`<span style="color:${behind ? '#f87171' : '#4ade80'};">${this.escapeHtml(text)}</span>`);
    }
    // The roll on the front of the box from kick-off, staff only (owner
    // 11/19 "game needs it too after game starts") — EventScreen._boxAttHtml.
    const att = this._boxAttHtml(this._personIdFor(playerId));
    if (!bits.length) return att;
    return `<div style="font-size:11px;font-weight:700;line-height:1.15;color:rgba(255,255,255,0.85);text-align:center;display:flex;flex-wrap:wrap;gap:1px 5px;justify-content:center;">${bits.join('')}</div>${att}`;
  }

  // ── Hooks a game kind fills ───────────────────────────────────────
  // Every game (youth, women, men) shows each player's recent practices as
  // a mini calendar in his box (owner 11/20 "it shold look like men. it can
  // even show attendance even though it doesn't have criteria. same with
  // women" → "all youth should show practice attendance right for games?").
  // The base draws it plain — no criterion, so a neutral total and box;
  // MensGameScreen colours both by the week's verdict.  🌟 All-Stars games
  // read each kid's own team's practices (mig 1615, server side).
  _plainStripColour() { return '#e2e8f0'; }   // neutral: no criterion to colour by
  _practiceRow(playerId) {
    const s = this.stats ? this.stats.get(Number(playerId)) : null;
    return s && Array.isArray(s.practices) && s.practices.length ? s : null;
  }
  // under a name on the live card
  _practiceNoteBits(playerId) {
    const s = this._practiceRow(playerId);
    if (!s) return [];
    const total = String((Number(s.practicesAttended) || 0) + (Number(s.practicesProjected) || 0));
    const strip = this._weekStripHtml(s, { colour: this._plainStripColour(), tokens: { proj_total: total } });
    return strip ? [strip] : [];
  }
  // a colour → that player is drawn as a box
  _lineupBoxColor(playerId) { return this._practiceRow(playerId) ? this._plainStripColour() : null; }
  // the key on the card (eligibility strip_legend_plain, mig 1616)
  _cardLegend() {
    if (!this.stats || ![...this.stats.values()].some(s => Array.isArray(s.practices) && s.practices.length)) return '';
    return this._eligCopy('strip_legend_plain');
  }

  // The week as a mini calendar, no words (owner 11/18 "would it be better
  // with a mini calendar on each box with green check mark for made it. and
  // yellow for projected … and total at end either green or yellow or red"
  // → "then we wouldn't need words?").  One cell per day in the week's
  // window (barn night included), weekday letter over a mark:
  //   ✓ green   made (marked present / late / excused)
  //   ✓ yellow  still ahead, said Going (projected)
  //   ✗ red     said Not going, or said Going and wasn't marked present
  //   (blank)   no answer
  // then the total: made + Going as one number, green made the need /
  // yellow on pace / red short.
  // The key is one line on the card (eligibility strip_legend).
  _weekStripHtml(s, { made, colour, tokens }) {
    const list = Array.isArray(s && s.practices) ? s.practices : [];
    if (!list.length) return '';
    const days = new Map();
    for (const p of list) {
      const at = new Date(p.startsAt || p.date);
      if (isNaN(at)) continue;
      const key = at.toLocaleDateString('en-CA', { timeZone: 'America/New_York' });
      if (!days.has(key)) days.set(key, { at, sessions: [] });
      days.get(key).sessions.push(p);
    }
    const cells = [...days.entries()].sort((a, b) => a[0].localeCompare(b[0])).map(([, d]) => {
      const ss = d.sessions;
      const st = ss.some(p => !p.future && p.attended) ? 'made'
        : ss.some(p => p.future && p.rsvp === 'yes') ? 'proj'
        : ss.some(p => p.rsvp === 'no' || (!p.future && p.rsvp === 'yes')) ? 'miss' : 'none';
      // A mark only when they answered (owner 11/18 "x or check if it was set.
      // if it was not set at all then just make it clear blank").
      const [mark, fg, bg] = { made: ['✓', '#052e16', '#4ade80'], proj: ['✓', '#422006', '#facc15'],
                               miss: ['✗', '#fff', '#dc2626'], none: ['', 'transparent', 'transparent'] }[st];
      const letter = d.at.toLocaleDateString('en-US', { weekday: 'narrow', timeZone: 'America/New_York' });
      const kinds = [...new Set(ss.map(p => p.kind).filter(Boolean))].join(', ');
      return `<span title="${this.escapeHtml(`${d.at.toLocaleDateString('en-US', { weekday: 'short', month: 'numeric', day: 'numeric', timeZone: 'America/New_York' })} ${kinds}`)}" style="display:inline-flex; flex-direction:column; align-items:center; gap:1px;">
          <span style="font-size:8px; font-weight:800; opacity:0.75; line-height:1;">${this.escapeHtml(letter)}</span>
          <span style="width:14px; height:14px; box-sizing:border-box; border-radius:3px; background:${bg}; color:${fg}; ${st === 'none' ? 'border:1px solid rgba(255,255,255,0.45);' : ''} font-size:10px; font-weight:900; line-height:14px; text-align:center;">${mark}</span>
        </span>`;
    }).join('');
    // One number: made + said Going; the colour says the verdict — green made
    // the need already, yellow the Goings would, red short (owner 11/18 "1
    // actual and 1 projected then it says 2 but its green … 0 actual and like
    // 3 projected it would be a 3 and it would be yellow").
    const total = tokens.proj_total;
    return `<span style="display:inline-flex; align-items:flex-end; gap:2px;">${cells}
        <span style="margin-left:3px; padding:0 4px; height:14px; line-height:14px; border-radius:3px; background:${colour}; color:#0f172a; font-size:10px; font-weight:900;">${this.escapeHtml(total)}</span></span>`;
  }

  // The verdict in words, as the name's tooltip (copy tier overall_<state>).
  _eligNameTitle(playerId) {
    const v = this._eligVerdict(playerId);
    const text = v ? this._eligCopy('overall_' + v) : '';
    return text ? `title="${this.escapeHtml(text)}" ` : '';
  }

  // Everyone's Practice Criteria under the card (owner 2026-09-26: "full
  // detail of everyone but themselves criteria status should be
  // highlighted").  Alphabetical by last name, the viewer's own row lit.
  _renderRosterCriteria() {
    if (!this.roster || !this.roster.length || !this.stats.size) return '';
    const heading = this._eligCopy('roster_heading');
    const rows = [...this.roster]
      .filter(p => this.stats.has(Number(p.id)))
      .sort((a, b) => (a.lastName || a.name || '').toLowerCase().localeCompare((b.lastName || b.name || '').toLowerCase()));
    if (!rows.length) return '';
    const html = rows.map(p => {
      const s = this.stats.get(Number(p.id));
      const st = this._criteriaState(s);
      const text = this._eligCopy('row_' + st.state, st.tokens);
      const mine = this.myPlayerId != null && Number(p.id) === this.myPlayerId;
      const [bg, fg] = st.colour;
      const rt = this._rsvpTimingState(s);
      const rtText = rt ? this._eligCopy('rsvp_row_' + rt.state, rt.tokens) : '';
      const pill = (label, [pbg, pfg]) => `<span style="padding:2px 9px; border-radius:999px; background:${pbg}; color:${pfg}; font-size:0.68rem; font-weight:700; white-space:nowrap;">${this.escapeHtml(label)}</span>`;
      return `<div style="display:flex; justify-content:space-between; align-items:center; gap:8px; padding:7px var(--space-3); border-bottom:1px solid var(--border-color);
                          ${mine ? 'background:rgba(96,165,250,0.12); box-shadow:inset 3px 0 0 #60a5fa;' : ''}">
        <span ${this._eligNameTitle(p.id)}style="font-size:0.9rem; ${mine ? 'font-weight:700;' : ''} ${this._eligNameStyle(p.id)}">${this.escapeHtml(p.name)}${mine ? ' <span style="font-size:0.65rem; opacity:0.7;">(you)</span>' : ''}</span>
        <span style="flex:0 1 auto; display:flex; flex-wrap:wrap; justify-content:flex-end; gap:4px;">${pill(text || st.state, [bg, fg])}${rtText ? pill(rtText, rt.colour) : ''}</span>
      </div>`;
    }).join('');
    return `
      <details data-ec-fold="criteria" ${this.foldOpen('criteria') ? 'open' : ''} style="max-width:540px; margin:0 auto var(--space-3);">
        <summary style="cursor:pointer; margin: var(--space-3) 0 4px; font-size:0.8rem; font-weight:800; letter-spacing:0.06em; text-transform:uppercase; opacity:0.8;">${this.escapeHtml(heading || '')} (${rows.length})</summary>
        <div style="border-top:1px solid var(--border-color); border-radius:4px; overflow:hidden;">${html}</div>
      </details>`;
  }

  _renderMyEligibility() {
    if (this.myPlayerId == null) return '';
    const s = this.stats.get(this.myPlayerId);
    if (!s || !Array.isArray(s.practices)) return '';
    const future    = s.practices.filter(p => p.future);
    const DOW = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
    const when = (p) => {
      const d = new Date(p.startsAt || p.date);
      if (isNaN(d)) return '';
      const h = d.getHours(), m = d.getMinutes();
      const t = `${((h + 11) % 12) + 1}${m ? ':' + String(m).padStart(2, '0') : ''} ${h < 12 ? 'AM' : 'PM'}`;
      return `${DOW[d.getDay()]} ${d.getMonth() + 1}/${d.getDate()} ${t}`;
    };
    const st = this._criteriaState(s);
    const { tokens } = st;
    tokens.cutoff = s.cutoff ? (() => { const d = new Date(s.cutoff + 'T12:00:00'); return `${DOW[d.getDay()]} ${d.getMonth() + 1}/${d.getDate()}`; })() : '';
    const [bg, fg] = st.colour;
    const pillText = this._eligCopy('pill_' + st.state, tokens);
    if (!pillText) return '';   // no copy row → nothing to say (never hard-code it)
    // Week rule (migs 562/804/805): its own explainer — a weekday game
    // this week (none needed), practice days − 3, or none needed.
    // neededReason (mig 806) names the rule fh_starter_needed applied.
    const rule = s.weekMode
      ? this._eligCopy(s.neededReason === 'weekday_game' ? 'rule_week_weekday_game'
          : st.needed === 0 ? 'rule_week_zero'
          : (s.neededReason !== 'days' && Number(s.missedDays) > 0) ? 'rule_week_reduced'
          : Number(tokens.extra) > 0 ? 'rule_week_extra' : 'rule_week', tokens)
      : this._eligCopy(s.extended ? 'rule_extended' : 'rule', tokens);
    const legend = this._eligCopy('legend');
    // The second criterion: the game's own RSVP in by its deadline (mig 507).
    const rt = this._rsvpTimingState(s);
    const rtPill = rt ? this._eligCopy('rsvp_pill_' + rt.state, rt.tokens) : '';
    const rtRule = rt ? this._eligCopy('rsvp_rule', rt.tokens) : '';

    const chip = (p) => {
      const ok = !!p.attended;
      const label = when(p).replace(/ \d+(:\d+)? [AP]M$/, '');
      // 'Excused' counts toward the criterion (mig 563) but is named, not
      // passed off as Present — the coach marked an absolved absence.
      const status = p.future ? (ok ? 'Going' : (p.rsvp === 'no' ? 'Out' : 'No answer'))
                              : (p.status === 'excused' ? 'Excused' : ok ? 'Present' : 'Absent');
      return `<span title="${this.escapeHtml(status)}" style="display:inline-flex; flex-direction:column; align-items:center; gap:1px; min-width:52px; padding:4px 6px; border-radius:8px; font-size:0.62rem;
        background:${ok ? 'rgba(34,197,94,0.18)' : 'rgba(239,68,68,0.14)'}; border:1px solid ${ok ? '#22c55e' : '#ef4444'}; ${p.future ? 'opacity:0.8;' : ''}">
        <span style="font-weight:700;">${this.escapeHtml(label)}</span><span>${p.future ? '📅 ' : ''}${this.escapeHtml(status)}</span></span>`;
    };
    const remedy = future.length
      ? future.map(p => {
          const going = p.rsvp === 'yes', out = p.rsvp === 'no';
          const b = (resp, on, label, onBg) => `<button type="button" data-elig-rsvp="${resp}" data-fh-event-id="${p.fhEventId}"
              style="padding:4px 10px; border-radius:999px; border:1px solid ${on ? onBg : 'var(--border-color)'}; background:${on ? onBg : 'transparent'};
                     color:${on ? '#fff' : 'var(--text-primary)'}; font-size:0.72rem; font-weight:700; cursor:pointer;">${label}</button>`;
          return `<div style="display:flex; justify-content:space-between; align-items:center; gap:8px; padding:6px 0; border-top:1px solid var(--border-color);">
            <div style="min-width:0;">
              <div style="font-size:0.82rem; font-weight:600;">${this.escapeHtml(when(p))}</div>
              ${p.location ? `<div style="font-size:0.68rem; opacity:0.65; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">${this.escapeHtml(p.location)}</div>` : ''}
            </div>
            <div style="display:flex; gap:6px; flex:0 0 auto;">${b('yes', going, 'Going', '#166534')}${b('no', out, 'Out', '#7f1d1d')}</div>
          </div>`;
        }).join('')
      : `<div style="font-size:0.78rem; opacity:0.7; padding:4px 0;">${this.escapeHtml(this._eligCopy('remedy_none'))}</div>`;

    // The game's own Going / Out, so a missing answer is fixed right here.
    const gameRemedy = (() => {
      if (!rt || !s.gameFhEventId) return '';
      const going = s.gameRsvp === 'yes', out = s.gameRsvp === 'no';
      const b = (resp, on, label, onBg) => `<button type="button" data-elig-rsvp="${resp}" data-fh-event-id="${s.gameFhEventId}"
          style="padding:4px 10px; border-radius:999px; border:1px solid ${on ? onBg : 'var(--border-color)'}; background:${on ? onBg : 'transparent'};
                 color:${on ? '#fff' : 'var(--text-primary)'}; font-size:0.72rem; font-weight:700; cursor:pointer;">${label}</button>`;
      return `<div style="display:flex; justify-content:space-between; align-items:center; gap:8px; padding-top:8px; margin-top:8px; border-top:1px solid var(--border-color);">
        <div style="font-size:0.82rem; font-weight:600;">${this.escapeHtml(this._eligCopy('rsvp_remedy_heading'))}</div>
        <div style="display:flex; gap:6px; flex:0 0 auto;">${b('yes', going, 'Going', '#166534')}${b('no', out, 'Out', '#7f1d1d')}</div>
      </div>`;
    })();
    const overall = this._overallEligibility(st, rt);
    const overallText = this._eligCopy('overall_' + overall.state);
    const box = (heading, inner) => `
        <div style="margin-top:10px; padding:10px; border:1px solid var(--border-color); border-radius:8px;">
          ${heading ? `<div style="font-size:0.68rem; letter-spacing:0.05em; text-transform:uppercase; font-weight:700; opacity:0.8; margin-bottom:6px;">${this.escapeHtml(heading)}</div>` : ''}
          ${inner}
        </div>`;
    const pill = (text, [pbg, pfg], attr = '') => `<div ${attr} style="display:inline-block; padding:4px 12px; border-radius:999px; background:${pbg}; color:${pfg}; font-size:0.8rem; font-weight:700;">${this.escapeHtml(text)}</div>`;

    // Header verdict on top, then one box per criterion (owner 2026-10-01:
    // "2 boxes. one for practice criteria and one for rsvp on time for
    // game and have eligibility at top as header").
    return `
      <details class="public-card" data-gc-eligibility data-ec-fold="my_eligibility" ${this.foldOpen('my_eligibility') ? 'open' : ''} style="max-width:540px; margin:0 auto var(--space-3); padding: var(--space-3);">
        <summary style="cursor:pointer; list-style-position:inside;">
          ${this._eligCopy('card_heading') ? `<span style="font-size:0.8rem; font-weight:800; letter-spacing:0.06em; text-transform:uppercase; opacity:0.8; margin-right:6px;">${this.escapeHtml(this._eligCopy('card_heading'))}</span>` : ''}
          ${overallText ? pill(overallText, overall.colour, `data-gc-elig-overall="${overall.state}"`) : ''}
        </summary>
        <div data-gc-elig-msg style="font-size:0.72rem; min-height:0;"></div>
        ${this._duesAlternateBox(s, box)}
        ${box(this._eligCopy('practice_box_heading'), `
          ${pill(pillText, [bg, fg])}
          ${rule ? `<div style="font-size:0.72rem; opacity:0.7; margin-top:6px;">${this.escapeHtml(rule)}</div>` : ''}
          ${legend ? `<div style="font-size:0.68rem; opacity:0.6; margin-top:4px; display:flex; gap:6px; align-items:flex-start;">
            <span style="flex:0 0 auto; display:inline-flex; gap:2px; margin-top:2px;"><span style="width:8px;height:8px;border-radius:50%;background:#22c55e;display:inline-block;"></span><span style="width:8px;height:8px;border-radius:50%;background:#eab308;display:inline-block;"></span><span style="width:8px;height:8px;border-radius:50%;background:#ef4444;display:inline-block;"></span></span>
            <span>${this.escapeHtml(legend)}</span></div>` : ''}
          <div style="font-size:0.68rem; letter-spacing:0.05em; text-transform:uppercase; opacity:0.7; margin-top:10px;">${this.escapeHtml(this._eligCopy('window_heading'))}</div>
          <div style="display:flex; flex-wrap:wrap; gap:4px; margin-top:4px;">${s.practices.map(chip).join('')}</div>
          <div style="font-size:0.68rem; letter-spacing:0.05em; text-transform:uppercase; opacity:0.7; margin-top:10px;">${this.escapeHtml(this._eligCopy('remedy_heading'))}</div>
          <div>${remedy}</div>`)}
        ${rtPill ? box(this._eligCopy('rsvp_box_heading'), `
          ${pill(rtPill, rt.colour, `data-gc-rsvp-timing="${rt.state}"`)}
          ${rtRule ? `<div style="font-size:0.72rem; opacity:0.7; margin-top:6px;">${this.escapeHtml(rtRule)}</div>` : ''}
          ${gameRemedy}`) : ''}
      </details>`;
  }

  // Going / Out on a practice inside the eligibility card; tapping the
  // answer already given clears it (like #my).  Re-reads the lineup
  // payload afterwards so the pill and chips reflect the new projection.
  async _setEligibilityRsvp(btn) {
    const fhEventId = Number(btn.dataset.fhEventId);
    const response = btn.dataset.eligRsvp === 'no' ? 'no' : 'yes';
    const s = this.myPlayerId != null ? this.stats.get(this.myPlayerId) : null;
    const p = s && Array.isArray(s.practices) ? s.practices.find(x => Number(x.fhEventId) === fhEventId) : null;
    const isGame = !!(s && Number(s.gameFhEventId) === fhEventId);
    const clearing = isGame ? s.gameRsvp === response : !!(p && p.rsvp === response);
    const payload = { fh_event_id: fhEventId };
    if (!clearing) payload.response = response;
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
      const again = await this.auth.fetch(`/api/eligibility/lineup/${this.matchId}`);
      const body = await again.json().catch(() => null);
      if (body && body.success && body.data) {
        this.stats = new Map();
        for (const row of (body.data.rosterStats || [])) this.stats.set(Number(row.playerId), row);
      }
      this._render();
    } catch (err) {
      btn.disabled = false;
      const msg = this.element.querySelector('[data-gc-elig-msg]');
      if (msg) msg.innerHTML = `<span style="color:#f87171;">Could not save: ${this.escapeHtml(err.message)}</span>`;
    }
  }

  _renderPlayerNotes(byZone) {
    if (this.everyonePlays) return this._everyoneNoteHtml();
    if (byZone.starter.length === 0) {
      return `
        <div class="public-card" style="text-align:center; opacity:0.85; padding: var(--space-4);">
          🔒 Game Center not published yet
        </div>`;
    }
    const alternates = [...byZone.alternate].sort((a, b) =>
      (a.lastName || a.name || '').toLowerCase().localeCompare((b.lastName || b.name || '').toLowerCase()));
    if (!alternates.length) return '';
    return `
      <details data-ec-fold="player_alternates" ${this.foldOpen('player_alternates') ? 'open' : ''} style="max-width:540px; margin:0 auto;">
        <summary style="cursor:pointer; margin: var(--space-4) 0 4px; font-size:0.8rem; font-weight:800; letter-spacing:0.06em; text-transform:uppercase; opacity:0.8;">Alternates (${alternates.length})</summary>
        <div style="border-top:1px solid var(--border-color); border-radius:4px; overflow:hidden;">
          ${alternates.map(p => `
            <div style="padding:8px var(--space-3); border-bottom:1px solid var(--border-color);">
              <span ${this._eligNameTitle(p.id)}style="font-size:0.95em; ${this._eligNameStyle(p.id)}">${this.escapeHtml(p.name)}</span> ${this._duesFlag(p)}
            </div>`).join('')}
        </div>
      </details>`;
  }
}

Mixin.into(GameCenterScreen, GameCenterEligibility);
