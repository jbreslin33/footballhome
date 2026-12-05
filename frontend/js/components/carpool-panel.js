// CarpoolPanel — the 🚗 panel, shared by Game Center (games) and the Event
// Center (practices; owner 2026-10-19: "this should be for practices too!").
// One implementation so the two screens can't drift (migs 601/608/609).
//
// Upgrades over the mig-601 panel (owner 2026-10-19: "show 3 options and
// the estimated time … option 1: Goto Driver house at x time, option 2:
// driver does pickup … option 3: nuetral spot like lighthosue … it might
// say Carly is requesting ride. it would take you an addditional x minutes
// … but it not be publlic knowlege"):
//   • "I can drive" opens the 3-option picker (GET …/options), each with
//     leave/pickup times computed back from the event's arrival time;
//     accepting POSTs the chosen plan and the card shows it from then on.
//   • Open requests carry a per-viewer "+X minutes" nudge; the server
//     sends the pickup address only to the requester, the accepted driver
//     and staff — this panel just renders what it's given.
// All wording is the DB's (MessageCopy kind 'carpool').
//
// Host contract: new CarpoolPanel(auth, { fhEventId: () => id|null,
// rerender: () => void, toast: (msg) => void, escapeHtml: (t) => string }).
// The host's click delegation routes every [data-gc-cp] press to click(btn),
// renders html() into its layout, and calls load() when its event changes.
class CarpoolPanel {
  constructor(auth, host) {
    this.auth = auth;
    this.host = host;
    this.data = null;        // {viewerPersonId, requests, riders}
    this.formFor = null;     // personId whose request form is open
    this.optionsFor = null;  // request id whose plan picker is open
    this.options = null;     // {options: [...], missing} for optionsFor
    this.busy = false;
    this.depAddOpen = null;   // 'there' | 'home' — the open ＋ Create form (mig 5252)
    this.draft = null;        // that form's values + worked-out time
    this.editCar = null;      // stop id whose edit form is open
    this.stopFor = null;      // carpool id whose ＋ stop form is open
  }

  _copy(tier, tokens = {}) { return window.MessageCopy ? MessageCopy.block('carpool', tier, tokens) : ''; }
  _esc(t) { return this.host.escapeHtml(t); }

  _fmtAddress(r) {
    const line1 = [r.address1, r.address2].filter(Boolean).join(', ');
    const line2 = [r.city, [r.state, r.zip].filter(Boolean).join(' ')].filter(Boolean).join(', ');
    return [line1, line2].filter(Boolean).join(', ');
  }

  async load() {
    this.data = null;
    const id = this.host.fhEventId();
    if (!id) return;
    try {
      const res = await this.auth.fetch(`/api/carpool/${id}`);
      const body = await res.json().catch(() => null);
      this.data = (res.ok && body && body.success) ? body : null;
    } catch (err) {
      this.data = null;
    }
  }

  // The agreed (or offered) plan line, one wording per kind.
  _planLine(kind, tokens) {
    if (kind === 'driver_home')
      return this._copy('opt_driver_home', tokens) || `${tokens.rider} comes to the driver's place — leave together by ${tokens.leave}.`;
    if (kind === 'rider_home')
      return this._copy('opt_rider_home', tokens) || `Driver picks ${tokens.rider} up — leave by ${tokens.leave}, pickup about ${tokens.pickup} (+${tokens.minutes} min).`;
    if (kind === 'midpoint') {
      // The computed neutral point; its address follows pickup-address
      // privacy, so a viewer who may not see it gets the line without one.
      if (!tokens.spot) return `Meeting halfway — driver leaves by ${tokens.leave}.`;
      return this._copy('opt_midpoint', tokens) || `Meet in the middle at ${tokens.spot} by ${tokens.pickup} — driver leaves by ${tokens.leave}.`;
    }
    return this._copy('opt_spot', tokens) || `Meet at ${tokens.spot} by ${tokens.pickup} — driver leaves by ${tokens.leave}.`;
  }

  // The rider's multi-select, as the driver reads it on an open request.
  _willingLabels(w) {
    if (!w) return [];
    const L = [];
    if (w.riderHome)  L.push(this._copy('will_rider_home')  || 'Pick me up at my address');
    if (w.driverHome) L.push(this._copy('will_driver_home') || "I can get to the driver's place");
    if (w.spot)       L.push(this._copy('will_spot')        || 'Meet at a club spot (like Lighthouse Field)');
    if (w.midpoint)   L.push(this._copy('will_midpoint')    || "Meet somewhere in the middle — we'll suggest the address");
    return L;
  }

  _optionPicker(r) {
    const esc = (t) => this._esc(t);
    const o = this.options;
    if (!o) return `<div style="font-size:0.7rem; opacity:0.7; margin-top:4px;">…</div>`;
    const head = `<div style="font-size:0.7rem; font-weight:700; margin-top:6px;">${esc(this._copy('pick_title') || 'How do you want to do the pickup?')}</div>`;
    if (!o.options || !o.options.length) {
      // No estimate possible (an address or the venue is not on file):
      // the plan still works, just without times.
      return `${head}
        <div style="font-size:0.68rem; color:#f59e0b; margin:3px 0;">${esc(this._copy('no_geo') || 'No drive-time estimate — an address is missing.')}</div>
        <button class="btn btn-primary" data-gc-cp="accept-with" data-cp-id="${r.id}" data-kind=""
                ${this.busy ? 'disabled' : ''} style="padding:4px 10px; font-size:0.7rem;">${esc(this._copy('accept') || 'I can drive')}</button>`;
    }
    const rows = o.options.map(opt => {
      const tokens = { rider: r.name, leave: opt.leaveAt, pickup: opt.pickupAt, minutes: opt.extraMinutes, spot: opt.spotName || '' };
      return `
        <button class="btn btn-secondary" data-gc-cp="accept-with" data-cp-id="${r.id}"
                data-kind="${opt.kind}" data-spot="${opt.spotId || ''}" ${this.busy ? 'disabled' : ''}
                style="display:block; width:100%; text-align:left; margin-top:4px; padding:7px 10px;
                       font-size:0.72rem; min-height:0; white-space:normal; line-height:1.35;">
          ${esc(this._planLine(opt.kind, tokens))}
          ${opt.extraMinutes > 0 ? `<span style="opacity:0.7;"> (+${Number(opt.extraMinutes)} min)</span>` : ''}
        </button>`;
    }).join('');
    return head + rows;
  }

  // 🚗 Carpools (migs 1101/1102; owner 2026-11-05: "this has to not be
  // confusing. it should be clear who is driving and who is passenger and
  // where they are meeting and when").  One card per car: the driver, the
  // stops + times, seats, passengers; ONE button for the viewer.  Whoever
  // created it drives; only they (or a club admin) edit, add / remove
  // passengers or delete.  Anyone on the game can create one.
  //
  // Mig 5252 (owner 12/05: "guys for practice need rides home … and rides
  // back on games … so we need a simple system"): two sections, 🚗 Rides
  // there and 🏠 Rides home, each with one-tap "🙋 I need a ride" and its
  // own cars.  A car there gets its times worked out from where it leaves
  // ("default to how long it takes from my house … 30 minutes buffer for
  // meeting time … then allow edit after"), stop by stop ("my house, lh,
  // game"); a car home leaves the field at the end and drops off.
  _departuresHtml() {
    const cp = this.data;
    if (!(cp.carpools || []).length && !cp.canCreate && !(cp.needs || []).length) return '';
    return ['there', 'home'].map(dir => this._directionHtml(dir)).join('');
  }

  _btn(attrs, label, cls = 'btn-secondary', extra = '') {
    return `<button class="btn ${cls}" ${attrs} ${this.busy ? 'disabled' : ''} style="padding:5px 12px; font-size:0.74rem; font-weight:700; ${extra}">${label}</button>`;
  }
  _lbl(text, field) { return `<label style="display:flex; flex-direction:column; gap:2px; font-size:0.66rem; opacity:0.9;">${this._esc(text)}${field}</label>`; }
  _inp(f, val, ph, type = 'text') {
    return `<input data-f="${f}" type="${type}" value="${this._esc(val || '')}" placeholder="${this._esc(ph || '')}"
        style="font-size:0.74rem; padding:6px 7px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary); min-width:0;">`;
  }
  _seatsSel(v) {
    return `<select data-f="seats" style="font-size:0.74rem; padding:6px 7px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary);">
        ${[2,3,4,5,6,7,8,9,10,11,12].map(n => `<option value="${n}" ${Number(v || 5) === n ? 'selected' : ''}>${n}</option>`).join('')}</select>`;
  }

  // The worked-out time's reason, under the time box.
  _sugHint(sug) {
    if (!sug) return '…';
    if (sug.drive == null) return this._copy('auto_none') || 'No drive estimate for that address — set the time yourself.';
    if ((sug.labels || []).length > 1) return `${(this.draft && this.draft.timeTouched) ? '' : sug.labels.join(' → ') + ' → '}${this._copy('route_arrive', { time: sug.arrive, buffer: sug.buffer }) || `there ${sug.arrive} (${sug.buffer} min early)`}`;
    return this._copy('auto_hint', { drive: sug.drive, buffer: sug.buffer, meet: sug.meet })
      || `≈ ${sug.drive} min drive + ${sug.buffer} min early for the ${sug.meet} meeting time`;
  }

  _directionHtml(dir) {
    const cp = this.data;
    const esc = (t) => this._esc(t);
    const home = dir === 'home';
    const cars = (cp.carpools || []).filter(c => (c.direction || 'there') === dir);
    const needs = (cp.needs || []).filter(n => n.direction === dir);
    const me = Number(cp.viewerPersonId);
    const mineRiders = (cp.riders || []).filter(k => k.mine !== false);
    const btn = (...a) => this._btn(...a), lbl = (...a) => this._lbl(...a), inp = (...a) => this._inp(...a);
    const fromField = (place, address, sel) => lbl(this._copy('car_from_label') || 'Leaving from', this._fromFieldHtml(place, address, sel));
    const riding = new Set(cars.flatMap(c => [Number(c.driver.personId), ...(c.stops || []).flatMap(st => (st.passengers || []).map(p => Number(p.personId)))]));
    const needIds = new Set(needs.map(n => Number(n.personId)));

    // 🙋 One tap: "I need a ride there / home" (self + own kids), and who asked.
    const needBtns = mineRiders.filter(k => !riding.has(Number(k.personId))).map(k => {
      const self = Number(k.personId) === me;
      if (needIds.has(Number(k.personId))) return `<span style="display:inline-flex; gap:6px; align-items:center; font-size:0.74rem; font-weight:700; color:#22c55e;">
          ${esc(this._copy('need_asked', { who: self ? 'You' : k.name }) || `✓ ${self ? 'You' : k.name} asked for a ride`)}
          ${btn(`data-gc-cp="need-off" data-dir="${dir}" data-cp-person="${k.personId}"`, esc(this._copy('need_cancel') || 'Cancel'), 'btn-secondary', 'padding:2px 9px; font-size:0.68rem;')}</span>`;
      const label = self ? (this._copy(`need_${dir}`) || `🙋 I need a ride ${home ? 'home' : 'there'}`)
                         : (this._copy(`need_${dir}_kid`, { name: k.name }) || `🙋 ${k.name} needs a ride ${home ? 'home' : 'there'}`);
      return btn(`data-gc-cp="need-on" data-dir="${dir}" data-cp-person="${k.personId}"`, esc(label), 'btn-primary');
    }).join(' ');
    const needList = needs.length
      ? `<div style="font-size:0.74rem; font-weight:700; color:#fbbf24; margin-top:4px;">${esc(this._copy('need_list', { names: needs.map(n => n.name).join(', ') }) || `🙋 Needs a ride: ${needs.map(n => n.name).join(', ')}`)}</div>` : '';

    const cards = cars.map(c => this._carHtml(c, dir, needs)).join('');

    // ＋ Create: there = Leaving from (🏠 my house first) + the worked-out
    // time; home = the field + the end time.  Both editable.
    const d = this.draft && this.draft.dir === dir ? this.draft : null;
    const createForm = cp.canCreate && this.depAddOpen === dir && d ? `
      <div data-gc-cp-dep-form="new" style="display:grid; grid-template-columns:repeat(auto-fit, minmax(130px, 1fr)); gap:5px; margin-top:6px; padding:8px; border:1px dashed var(--border-color); border-radius:10px;">
        ${home
          ? lbl(this._copy('car_from_label') || 'Leaving from', `<span style="font-size:0.74rem; font-weight:700; padding:6px 0;">📍 ${esc((d.sug && d.sug.place) || '…')}</span>`)
          : this._stopRowsHtml(d)}
        ${lbl(this._copy('car_time_label') || 'Departure time', inp('time', d.time || '', '', 'time'))}
        ${lbl(this._copy('car_seats_label') || 'Seats in the car (count the driver)', this._seatsSel(d.seats || 5))}
        ${btn('data-gc-cp="dep-save"', esc(this._copy('car_save') || 'Create carpool'), 'btn-primary')}
        ${home ? '' : `<div data-cp-sug-hint style="grid-column:1/-1; font-size:0.68rem; opacity:0.85;">${esc(this._sugHint(d.sug))}</div>`}
      </div>` : '';
    const title = home ? (this._copy('dir_home_title') || '🏠 Rides home') : (this._copy('dir_there_title') || '🚗 Rides there');
    const create = home ? (this._copy('dir_home_create') || "＋ I'm driving home after") : (this._copy('dir_there_create') || "＋ I'm driving there");
    return `
      <div style="margin-bottom:12px; ${home ? 'padding-top:8px; border-top:1px solid var(--border-color);' : ''}">
        <div style="display:flex; align-items:center; gap:8px; flex-wrap:wrap;">
          <div style="font-size:0.84rem; font-weight:800;">${esc(title)}</div>
          ${cp.canCreate ? btn(`data-gc-cp="dep-add" data-dir="${dir}"`, esc(`${this.depAddOpen === dir ? '✕ ' : ''}${create}`)) : ''}
        </div>
        ${needList}
        ${needBtns.trim() ? `<div style="display:flex; gap:6px; flex-wrap:wrap; align-items:center; margin-top:5px;">${needBtns}</div>` : ''}
        ${createForm}${cards}
      </div>`;
  }

  _carHtml(c, dir, needs) {
    const cp = this.data;
    const esc = (t) => this._esc(t);
    const home = dir === 'home';
    const me = Number(cp.viewerPersonId);
    const mineRiders = (cp.riders || []).filter(k => k.mine !== false);
    const btn = (...a) => this._btn(...a), lbl = (...a) => this._lbl(...a), inp = (...a) => this._inp(...a);
    const driverFirst = c.driver.firstName || c.driver.name || '';
    const stops = c.stops || [];
    const pax = stops.flatMap(st => st.passengers || []);
    // seats = the whole car, driver included (owner 11/5), shared by every stop.
    const full = c.seats != null && pax.length >= c.seats - 1;
    const open = c.seats != null ? Math.max(0, c.seats - 1 - pax.length) : null;
    const seatsLine = c.seats != null
      ? (this._copy('car_seats', { seats: c.seats, taken: pax.length + 1, open }) || `${c.seats} seats · ${pax.length + 1} taken (driver included) · ${open} open`)
      : '';
    const iDrive = Number(c.driver.personId) === me;
    const people = mineRiders.filter(k => Number(k.personId) !== Number(c.driver.personId));
    const stopOf = (personId) => stops.find(st => (st.passengers || []).some(p => Number(p.personId) === Number(personId)));
    const t = (st) => ({ driver: driverFirst, place: st.place, time: st.departLabel });
    const stopTitle = (st, i) => home
      ? (i === 0 ? (this._copy('home_leaves', t(st)) || `Leaves ${st.place} after · ${st.departLabel}`)
                 : (this._copy('home_drop', t(st)) || `Drop-off: ${st.place} · about ${st.departLabel}`))
      : (this._copy('car_meet', t(st)) || `Leaving from ${st.place} · ${st.departLabel}`);
    const joinLabel = (st, i, k, self) => {
      if (!home) return self ? (this._copy('car_join_stop', t(st)) || `🙋 Ride with ${driverFirst} — pick me up at ${st.place}, ${st.departLabel}`)
                             : (this._copy('car_join_stop_kid', { ...t(st), name: k.name }) || `🙋 ${k.name} rides with ${driverFirst} — pick up at ${st.place}, ${st.departLabel}`);
      const base = self ? (i === 0 ? (this._copy('home_join', t(st)) || `🙋 Ride home with ${driverFirst}`)
                                   : (this._copy('home_join_stop', t(st)) || `🙋 Ride home with ${driverFirst} — drop me at ${st.place}`))
                        : (this._copy('home_join_kid', { ...t(st), name: k.name }) || `🙋 ${k.name} rides home with ${driverFirst}`) + (i === 0 ? '' : ` — ${st.place}`);
      return base;
    };

    const stopRows = stops.map((st, i) => {
      const names = (st.passengers || []).map(p => p.name).join(', ');
      const btns = iDrive ? '' : people.map(k => {
        const self = Number(k.personId) === me;
        const at = stopOf(k.personId);
        if (at && at.id === st.id) return '';                       // already here
        if (!at && full) return '';
        const label = at ? (this._copy('car_move_here') || 'Pick me up here instead') + (self ? '' : ` · ${k.name}`) : joinLabel(st, i, k, self);
        return btn(`data-gc-cp="dep-join" data-dep="${st.id}" data-cp-person="${k.personId}"`, esc(label), at ? 'btn-secondary' : 'btn-primary', 'white-space:normal; text-align:left;');
      }).join(' ');
      const staffX = c.canEdit ? (st.passengers || []).map(p => `<button data-gc-cp="dep-leave" data-dep="${st.id}" data-cp-person="${p.personId}" title="Take ${esc(p.name)} out" style="border:1px solid var(--border-color); border-radius:999px; background:none; color:inherit; cursor:pointer; font-size:0.66rem; padding:1px 7px;">✕ ${esc(p.name)}</button>`).join(' ') : '';
      const fieldRow = home && i === 0;   // the field: its time is the end, its place the venue
      return `
        <div style="margin-top:6px; padding:6px 8px; border-left:3px solid ${home ? '#a78bfa' : '#3b82f6'}; background:rgba(15,23,42,0.35); border-radius:6px;">
          <div style="font-size:0.8rem; font-weight:800; color:${home ? '#c4b5fd' : '#93c5fd'};">${stops.length > 1 ? `${i + 1}. ` : ''}📍 ${esc(stopTitle(st, i))}</div>
          ${st.address || st.place ? `<div style="font-size:0.7rem; opacity:0.85;"><a href="${esc(EventLabels.mapsUrl(st.address || st.place))}" target="_blank" rel="noopener" style="color:inherit;">${esc(st.address && st.address !== st.place ? st.address : (this._copy('car_map') || 'Map'))} ↗</a></div>` : ''}
          <div style="font-size:0.72rem; margin-top:2px;">👥 ${esc(names ? (this._copy('car_passengers_open', { n: st.passengers.length, names }) || `Passengers (${st.passengers.length}): ${names}`) : (this._copy('car_empty_v2') || 'No passengers yet'))}</div>
          ${btns.trim() ? `<div style="display:flex; gap:5px; flex-wrap:wrap; margin-top:4px;">${btns}</div>` : ''}
          ${c.canEdit ? `<div style="display:flex; gap:5px; flex-wrap:wrap; align-items:center; margin-top:4px;">${staffX}
              ${btn(`data-gc-cp="dep-edit-open" data-dep="${st.id}"`, esc(this._copy('car_edit') || 'Edit'))}
              ${i > 0 ? btn(`data-gc-cp="dep-remove" data-dep="${st.id}"`, esc(this._copy('car_remove_stop') || 'Remove stop')) : ''}</div>` : ''}
          ${c.canEdit && this.editCar === st.id ? `<div data-gc-cp-dep-form="${st.id}" data-orig-time="${esc(st.departHhmm)}" style="display:grid; grid-template-columns:repeat(auto-fit, minmax(130px, 1fr)); gap:5px; margin-top:6px;">
              ${fieldRow ? '' : lbl(home ? (this._copy('home_to_label') || 'Drop-off at') : (this._copy('car_from_label') || 'Leaving from'), this._fromFieldHtml(st.place, st.address))}
              ${lbl(this._copy('car_time_label') || 'Departure time', inp('time', st.departHhmm, '', 'time'))}
              ${i === 0 ? lbl(this._copy('car_seats_label') || 'Seats in the car (count the driver)', this._seatsSel(c.seats)) : ''}
              ${btn(`data-gc-cp="dep-update" data-dep="${st.id}"`, esc(this._copy('car_update') || 'Save changes'), 'btn-primary')}
            </div>` : ''}
        </div>`;
    }).join('');

    // My status in this carpool, said once at the top.
    const mineStatus = iDrive ? `<div style="font-size:0.76rem; font-weight:800; color:#22c55e; margin-top:3px;">${esc(this._copy('car_you_drive') || 'You are driving this carpool')}</div>`
      : people.map(k => {
        const at = stopOf(k.personId);
        if (!at) return '';
        const self = Number(k.personId) === me;
        // Mig 5255: your own stop's time AND when you get there — pickup +
        // the car's arrival going there; the drop-off time going home.
        const dropped = home && at.id !== (stops[0] && stops[0].id);
        const tk = { ...t(at), name: k.name, arrive: c.arriveLabel || '' };
        const msg = home
          ? (dropped
              ? (self ? (this._copy('home_you_drop', tk) || `✓ You're riding home with ${driverFirst} — dropped at ${at.place} about ${at.departLabel}`)
                      : (this._copy('home_kid_drop', tk) || `✓ ${k.name} rides home with ${driverFirst} — dropped at ${at.place} about ${at.departLabel}`))
              : (self ? (this._copy('home_you_ride', t(at)) || `✓ You're riding home with ${driverFirst}`) : `✓ ${k.name} rides home with ${driverFirst}`))
          : c.arriveLabel
            ? (self ? (this._copy('you_ride_arrive', tk) || `✓ You're riding with ${driverFirst} — picked up ${at.departLabel} at ${at.place}, there about ${c.arriveLabel}`)
                    : (this._copy('kid_ride_arrive', tk) || `✓ ${k.name} rides with ${driverFirst} — picked up ${at.departLabel} at ${at.place}, there about ${c.arriveLabel}`))
            : self ? (this._copy('car_you_ride_stop', t(at)) || `✓ You're riding with ${driverFirst} — pickup at ${at.place}, ${at.departLabel}`)
                   : `✓ ${k.name} rides with ${driverFirst} — pickup at ${at.place}, ${at.departLabel}`;
        return `<div style="display:flex; gap:6px; flex-wrap:wrap; align-items:center; margin-top:3px;"><span style="font-size:0.76rem; font-weight:800; color:#22c55e;">${esc(msg)}</span>
          ${btn(`data-gc-cp="dep-leave" data-dep="${at.id}" data-cp-person="${k.personId}"`, esc(self ? (this._copy('car_leave') || 'Leave this carpool') : (this._copy('car_leave_kid', { name: k.name }) || `Take ${k.name} out of this carpool`)))}</div>`;
      }).join('');

    // The driver's "Add a passenger…": who asked for a ride this way first.
    const needIds = new Set((needs || []).map(n => Number(n.personId)));
    const others = c.canEdit ? (cp.riders || []).filter(k => Number(k.personId) !== Number(c.driver.personId) && !pax.some(p => Number(p.personId) === Number(k.personId)))
      .sort((a, b) => Number(needIds.has(Number(b.personId))) - Number(needIds.has(Number(a.personId)))) : [];
    const addStopLabel = home ? (this._copy('home_add_stop') || '＋ Add a drop-off') : (this._copy('car_add_stop') || '＋ Add a pickup stop');
    const tools = c.canEdit ? `
      <div style="display:flex; gap:5px; flex-wrap:wrap; align-items:center; margin-top:8px; padding-top:6px; border-top:1px dashed var(--border-color);">
        ${!full && others.length && stops.length ? `<select data-gc-cp-dep-add="${stops[0].id}" style="font-size:0.7rem; padding:4px 6px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary); max-width:100%;">
            <option value="">${esc(this._copy('car_add_pick') || 'Add a passenger…')}</option>
            ${others.map(k => `<option value="${k.personId}">${needIds.has(Number(k.personId)) ? '🙋 ' : ''}${esc(k.name)}</option>`).join('')}</select>` : ''}
        ${btn(`data-gc-cp="dep-stop-open" data-dep="${c.id}"`, esc(`${this.stopFor === c.id ? '✕ ' : ''}${addStopLabel}`))}
        ${btn(`data-gc-cp="dep-retime" data-dep="${c.id}"`, esc(this._copy('auto_redo') || '⏱ Work out the times again'))}
        ${btn(`data-gc-cp="dep-remove" data-dep="${c.id}"`, esc(this._copy('car_delete') || 'Delete carpool'))}
      </div>
      ${this.stopFor === c.id ? `<div data-gc-cp-dep-form="stop-${c.id}" style="display:grid; grid-template-columns:repeat(auto-fit, minmax(130px, 1fr)); gap:5px; margin-top:6px;">
          ${lbl(home ? (this._copy('home_to_label') || 'Drop-off at') : (this._copy('car_from_label') || 'Leaving from'), this._fromFieldHtml('', ''))}
          ${lbl(this._copy('car_time_label') || 'Departure time', inp('time', '', this._copy('auto_ph') || 'auto', 'time'))}
          ${btn(`data-gc-cp="dep-stop-save" data-dep="${c.id}"`, esc(this._copy('car_save_stop') || 'Add stop'), 'btn-primary')}
        </div>` : ''}` : '';
    const autoLine = c.timeAuto && !home && stops.length > 1
      ? `<div style="font-size:0.68rem; opacity:0.8; margin-top:3px;">⏱ ${esc(this._copy('auto_hint_chain') || 'Times worked out from the drives, stop by stop')}</div>` : '';

    return `
      <div style="margin-top:8px; padding:9px 11px; border-radius:10px; border:1px solid var(--border-color); background:${home ? 'rgba(139,92,246,0.08)' : 'rgba(59,130,246,0.07)'};">
        <div style="font-size:0.88rem; font-weight:800;">${home ? '🏠' : '🚗'} ${esc(this._copy('car_driver', { driver: c.driver.name }) || `${c.driver.name} is driving`)}</div>
        ${seatsLine ? `<div style="font-size:0.74rem; font-weight:700; margin-top:2px;">💺 ${esc(seatsLine)}${full ? ` · <span style="color:#f59e0b;">${esc(this._copy('car_full') || 'Full')}</span>` : ''}</div>` : ''}
        ${mineStatus}
        ${stops.length > 1 && !home ? `<div style="font-size:0.72rem; opacity:0.85; margin-top:6px;">${esc(this._copy('car_stops') || "Pickup stops — pick the one you'll be at:")}</div>` : ''}
        ${stopRows}
        ${!home && c.arriveLabel ? `<div style="margin-top:6px; font-size:0.8rem; font-weight:800; color:#86efac;">${esc(this._copy('car_arrive', { time: c.arriveLabel }) || `🏁 Gets there about ${c.arriveLabel}`)}</div>` : ''}
        ${autoLine}
        ${tools}
      </div>`;
  }

  // The 📍 Leaving from control: a dropdown of the club spots + Other
  // address…; the typed box shows only while Other is picked (CSS :has —
  // no wiring).  An existing stop preselects its spot, else Other + its text.
  _fromFieldHtml(place, address, selected, withSave = false) {
    const esc = (t) => this._esc(t);
    const spots = (this.data && Array.isArray(this.data.spots)) ? this.data.spots : [];
    const myHome = this.data && this.data.myHome;   // mig 5252: 🏠 my house first
    const homeHit = !selected && myHome && ((address && address === myHome.address) || (place && place === myHome.name));
    const hit = selected ? spots.find(sp => String(sp.id) === String(selected))
                         : (!homeHit && spots.find(sp => (address && sp.address === address) || (place && sp.name === place)));
    const homeOn = selected ? selected === 'home' : !!homeHit;
    const typed = hit || homeOn ? '' : (address || place || '');
    const otherOn = selected ? selected === 'other' : (!hit && !homeOn && !!typed);
    const style = 'font-size:0.74rem; padding:6px 7px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary); min-width:0;';
    CarpoolPanel.ensureStyles();
    return `<span class="cp-from" style="display:flex; flex-direction:column; gap:4px;">
        <select data-f="from" style="${style}">
          <option value="" ${!hit && !otherOn && !homeOn ? 'selected' : ''}>${esc(this._copy('car_from_pick') || 'Pick where you leave from…')}</option>
          ${myHome ? `<option value="home" ${homeOn ? 'selected' : ''}>${esc(this._copy('from_home', { address: myHome.address }) || `🏠 My house — ${myHome.address}`)}</option>` : ''}
          ${spots.map(sp => `<option value="${sp.id}" ${hit && hit.id === sp.id ? 'selected' : ''}>${sp.mine ? esc(this._copy('from_mine', { name: sp.name }) || `⭐ ${sp.name}`) : esc(sp.name)} — ${esc(sp.address)}</option>`).join('')}
          <option value="other" ${otherOn ? 'selected' : ''}>${esc(this._copy('car_from_other') || 'Other address…')}</option>
        </select>
        <input data-f="from_other" class="cp-from-other" type="text" value="${esc(typed)}"
               placeholder="${esc(this._copy('car_from_other_ph') || 'Type the address')}" style="${style}">
        ${withSave ? `<span class="cp-from-other" style="font-size:0.68rem;">
            <input data-f="save_name" type="text" value="${esc(place || '')}" placeholder="${esc(this._copy('save_name_ph') || "Name it (e.g. Grandma's)")}" style="${style} width:100%; box-sizing:border-box; margin-bottom:3px;">
            <label style="display:inline-flex; gap:4px; align-items:center; margin-right:10px;"><input data-f="save_mine" type="checkbox"> ${esc(this._copy('save_mine') || '⭐ Save this place for me')}</label>
            ${this.data && this.data.canShare ? `<label style="display:inline-flex; gap:4px; align-items:center;"><input data-f="save_all" type="checkbox"> ${esc(this._copy('save_all') || '⭐ Save for every driver')}</label>` : ''}
          </span>` : ''}
      </span>`;
  }

  // { place, address } from a form's Leaving from: 🏠 my house → its
  // address; a spot → its name + its street address; Other → the typed
  // address as both.
  _fromValue(form) {
    const sel = form && form.querySelector('[data-f="from"]');
    const other = form && form.querySelector('[data-f="from_other"]');
    const v = sel ? sel.value : '';
    if (v === 'home' && this.data && this.data.myHome) return { place: this.data.myHome.address, address: this.data.myHome.address };
    if (v && v !== 'other') {
      const sp = ((this.data && this.data.spots) || []).find(x => String(x.id) === v);
      if (sp) return { place: sp.name, address: sp.address };
    }
    const typed = other ? other.value.trim() : '';
    return v === 'other' ? { place: typed, address: typed } : { place: '', address: '' };
  }

  // ＋ Create opened: a fresh draft (🏠 my house, else the first spot) and
  // its worked-out time.  The draft keeps typed values across re-renders
  // (the page refreshes itself every 15 s).
  _openCreate(dir) {
    const cp = this.data || {};
    const firstSpot = (cp.spots || [])[0];
    // Mig 5253: open on the driver's usual route (their last car there),
    // else 🏠 my house, else the first club spot.
    const asStop = (r) => {
      if (cp.myHome && (r.address === cp.myHome.address || r.place === cp.myHome.address)) return { from: 'home' };
      const sp = (cp.spots || []).find(x => (r.address && x.address === r.address) || x.name === r.place);
      return sp ? { from: String(sp.id) } : { from: 'other', other: r.address || r.place, name: r.address && r.place !== r.address ? r.place : '' };
    };
    const route = (cp.myRoute || []).map(asStop);
    const stops = route.length ? route : [{ from: cp.myHome ? 'home' : (firstSpot ? String(firstSpot.id) : 'other') }];
    this.draft = { dir, stops, time: '', timeTouched: false, seats: 5, sug: null };
    this.depAddOpen = dir;
    this.host.rerender();
    this._suggest();
  }

  // One stop row of the draft → { place, address }.
  _stopValue(st) {
    const cp = this.data || {};
    if (!st) return { place: '', address: '' };
    if (st.from === 'home' && cp.myHome) return { place: cp.myHome.address, address: cp.myHome.address };
    if (st.from === 'other') { const a = (st.other || '').trim(); return { place: (st.name || '').trim() || a, address: a }; }
    const sp = (cp.spots || []).find(x => String(x.id) === String(st.from));
    return sp ? { place: sp.name, address: sp.address } : { place: '', address: '' };
  }

  async _suggest() {
    const d = this.draft;
    if (!d) return;
    let stops = [];
    if (d.dir === 'there') {
      stops = d.stops.map(st => this._stopValue(st).address);
      if (!stops.length || stops.some(a => !a)) { d.sug = { drive: null }; this._paintDraft(); return; }
    }
    const ask = d.ask = (d.ask || 0) + 1;
    try {
      const res = await this.auth.fetch(`/api/carpool/${this.host.fhEventId()}/suggest`, {
        method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ direction: d.dir, stops }) });
      const body = await res.json().catch(() => null);
      if (this.draft !== d || ask !== d.ask) return;    // a newer ask won
      d.sug = res.ok && body && body.success ? body : { drive: null };
      if (!d.timeTouched && d.sug.time) d.time = d.sug.time;
    } catch (e) { d.sug = { drive: null }; }
    this._paintDraft();
  }

  // The create form's route (mig 5253; owner: "from house then lh sports,
  // or lh communtiy … but also add a custom spot"): Leaving from, then any
  // stops on the way, each with its worked-out time; ＋ adds a row.
  _stopRowsHtml(d) {
    const esc = (t) => this._esc(t);
    const labels = (d.sug && !d.timeTouched && d.sug.labels) || [];
    const rows = d.stops.map((st, i) => `
      <div data-cp-stop="${i}" style="grid-column:1/-1; display:flex; gap:6px; align-items:flex-end;">
        <div style="flex:1; min-width:0;">${this._lbl(i === 0 ? (this._copy('car_from_label') || 'Leaving from') : (this._copy('stop_row_label', { n: i + 1 }) || `Stop ${i + 1}`),
          this._fromFieldHtml(st.name || '', st.other || '', st.from, true))}</div>
        <span data-cp-stop-time="${i}" style="font-size:0.74rem; font-weight:800; color:#93c5fd; padding-bottom:7px; min-width:58px;">${esc(labels[i] || '')}</span>
        ${i > 0 ? this._btn(`data-gc-cp="stop-row-remove" data-i="${i}"`, esc(this._copy('stop_remove_row') || '✕'), 'btn-secondary', 'padding:4px 9px; margin-bottom:3px;') : ''}
      </div>`).join('');
    return rows + `<div style="grid-column:1/-1;">${this._btn('data-gc-cp="stop-row-add"', esc(this._copy('stop_add_way') || '＋ Add a stop on the way'))}</div>`;
  }

  // Patch the open create form in place (no re-render: the driver may be
  // typing an address in it).
  _paintDraft() {
    const d = this.draft;
    const form = d && document.querySelector('[data-gc-cp-dep-form="new"]');
    if (!form) { this.host.rerender(); return; }
    const time = form.querySelector('[data-f="time"]');
    if (time && !d.timeTouched) time.value = d.time || '';
    const hint = form.querySelector('[data-cp-sug-hint]');
    if (hint) hint.textContent = this._sugHint(d.sug);
    const labels = (d.sug && !d.timeTouched && d.sug.labels) || [];
    form.querySelectorAll('[data-cp-stop-time]').forEach(el => { el.textContent = labels[Number(el.dataset.cpStopTime)] || ''; });
    if (d.dir === 'home') this.host.rerender();   // the field's name comes with the answer
  }

  // Typing in the create form → the draft; a new Leaving from → a new time.
  static ensureListeners() {
    if (CarpoolPanel._listening) return;
    CarpoolPanel._listening = true;
    const on = (e) => {
      const el = e.target;
      const form = el && el.closest && el.closest('[data-gc-cp-dep-form="new"]');
      const panel = CarpoolPanel.active;
      if (!form || !panel || !panel.draft) return;
      const d = panel.draft, f = el.dataset.f;
      if (f === 'time') { d.time = el.value; d.timeTouched = true; panel._paintDraft(); return; }
      if (f === 'seats') { d.seats = Number(el.value) || 5; return; }
      const row = el.closest('[data-cp-stop]');
      const st = row && d.stops ? d.stops[Number(row.dataset.cpStop)] : null;
      if (!st) return;
      if (f === 'save_name') { st.name = el.value; return; }
      if (f === 'save_mine') { st.saveMine = el.checked; return; }
      if (f === 'save_all') { st.saveAll = el.checked; return; }
      if (f === 'from') { st.from = el.value; if (e.type === 'change') panel._suggest(); return; }
      if (f === 'from_other') {
        st.other = el.value;
        clearTimeout(panel._sugTimer);
        panel._sugTimer = setTimeout(() => panel._suggest(), 800);
      }
    };
    document.addEventListener('input', on, true);
    document.addEventListener('change', on, true);
  }

  static ensureStyles() {
    if (document.getElementById('cp-from-styles')) return;
    const st = document.createElement('style');
    st.id = 'cp-from-styles';
    st.textContent = '.cp-from .cp-from-other { display:none; } .cp-from:has(select[data-f="from"] option[value="other"]:checked) .cp-from-other { display:block; }';
    document.head.appendChild(st);
  }

  // The driver picked someone in a carpool's "Add a passenger…" dropdown.
  async departureAdd(depId, personId) {
    if (!depId || !personId) return;
    await this._post(`/api/carpool/departures/${depId}/join`, { person_id: Number(personId) });
  }

  async _post(url, body) {
    if (this.busy) return;
    this.busy = true; this.host.rerender();
    try {
      const res = await this.auth.fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body || {}) });
      const data = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
      await this.load();
      return true;
    } catch (err) {
      this.host.toast(`⚠ ${err.message}`);
      return false;
    } finally {
      this.busy = false; this.host.rerender();
    }
  }

  html() {
    const cp = this.data;
    if (!cp) return '';
    CarpoolPanel.active = this;
    CarpoolPanel.ensureListeners();
    const esc = (t) => this._esc(t);
    const me = Number(cp.viewerPersonId);
    const smsBtn = (person, rowId) => person.phone ? ContactPopup.button({
      key: `carpool:${rowId}:${person.personId}`, label: `💬 ${person.name || person.phone}`,
      recipients: [{ personId: person.personId, name: person.name || '', phone: person.phone }],
      messages: [ContactPopup.blankMessage()],
    }) : '';
    const act = (action, id, cls, label) => `<button class="btn ${cls}" data-gc-cp="${action}" data-cp-id="${id}" ${this.busy ? 'disabled' : ''} style="padding:3px 10px; font-size:0.7rem; font-weight:700;">${label}</button>`;

    const rows = (cp.requests || []).map(r => {
      const addr = this._fmtAddress(r);
      const mineReq = Number(r.requestedBy.personId) === me;
      // The rider (or a parent) can cancel too, whoever posted it (11/5).
      const canCancel = mineReq || Number(r.personId) === me || (cp.riders || []).some(k => k.mine && Number(k.personId) === Number(r.personId));
      const driver = r.acceptedBy;
      const iDrive = driver && Number(driver.personId) === me;
      const status = driver
        ? `<span style="color:#22c55e; font-weight:700;">${esc(this._copy('accepted_by', { driver: driver.name }) || `🚗 ${driver.name} is driving`)}</span>`
        : `<span style="color:#f59e0b; font-weight:700;">${esc(this._copy('needs_driver') || 'Needs a driver')}</span>`;
      const btns = [
        !driver && !mineReq ? act('options', r.id, 'btn-primary', esc(this._copy('accept') || 'I can drive')) : '',
        iDrive ? act('unaccept', r.id, 'btn-secondary', esc(this._copy('unaccept') || "Can't drive anymore")) : '',
        canCancel ? act('cancel', r.id, 'btn-secondary', esc(this._copy('cancel') || 'Cancel request')) : '',
      ].filter(Boolean).join(' ');
      // The personalized detour nudge — minutes, never the address.
      const nudge = !driver && !mineReq && r.extraMinutes != null
        ? `<div style="font-size:0.7rem; color:#60a5fa; margin-top:2px;">${esc(this._copy('nudge_extra', { name: r.name, minutes: r.extraMinutes }) || `${r.name} is requesting a ride — picking them up adds about ${r.extraMinutes} min for you.`)}</div>` : '';
      // What the rider said works for them (mig 610) — a would-be driver
      // reads this before opening the picker.
      const willList = this._willingLabels(r.willing);
      const willing = !driver && willList.length
        ? `<div style="font-size:0.68rem; opacity:0.8; margin-top:2px;">${esc(this._copy('willing_line', { name: r.name, list: willList.join(' · ') }) || `${r.name} is OK with: ${willList.join(' · ')}.`)}</div>` : '';
      // The agreed plan, once a driver picked one.
      const plan = driver && r.meetPlan && r.meetPlan.kind
        ? `<div style="font-size:0.7rem; color:#22c55e; margin-top:2px;">🗺 ${esc(this._planLine(r.meetPlan.kind, { rider: r.name, leave: r.meetPlan.leaveAt || '', pickup: r.meetPlan.pickupAt || '', minutes: r.meetPlan.extraMinutes ?? '', spot: r.meetPlan.spot || '' }))}</div>` : '';
      return `
        <div style="padding:7px 0; border-top:1px solid var(--border-color); font-size:0.76rem;">
          <div style="display:flex; align-items:center; gap:8px; flex-wrap:wrap;">
            <b>${esc(r.name)}</b> ${status}
            <span style="flex:1;"></span> ${btns}
          </div>
          ${nudge}${willing}${plan}
          ${addr ? `<div style="font-size:0.7rem; opacity:0.85; margin-top:2px;">📍 ${esc(this._copy('pickup_label') || 'Pickup')}: ${esc(addr)}</div>` : ''}
          ${r.note ? `<div style="font-size:0.7rem; opacity:0.75; margin-top:2px;">${esc(r.note)}</div>` : ''}
          ${this.optionsFor === r.id && !driver ? this._optionPicker(r) : ''}
          <div style="display:flex; gap:6px; flex-wrap:wrap; align-items:center; margin-top:3px; font-size:0.66rem; opacity:0.9;">
            <span style="opacity:0.7;">${esc(this._copy('asked_by', { name: r.requestedBy.name }) || `Asked by ${r.requestedBy.name}`)}</span>
            ${!mineReq ? smsBtn(r.requestedBy, r.id) : ''}
            ${driver && !iDrive ? smsBtn(driver, r.id) : ''}
          </div>
        </div>`;
    }).join('');

    // The rider's multi-select (mig 610; owner: "have option to set what i
    // am willing to do") — the driver later single-selects ONE of these.
    const willBoxes = `
      <div style="grid-column:1/-1; font-size:0.68rem; margin-top:2px;">
        <div style="font-weight:700; margin-bottom:3px;">${esc(this._copy('will_title') || "What works for you? Pick everything you'd be OK with — the driver chooses one.")}</div>
        ${[['rider_home', true,  this._copy('will_rider_home')  || 'Pick me up at my address'],
           ['driver_home', false, this._copy('will_driver_home') || "I can get to the driver's place"],
           ['spot', false,        this._copy('will_spot')        || 'Meet at a club spot (like Lighthouse Field)'],
           ['midpoint', false,    this._copy('will_midpoint')    || "Meet somewhere in the middle — we'll suggest the address"]]
          .map(([key, on, label]) => `
            <label style="display:flex; gap:6px; align-items:center; padding:2px 0; cursor:pointer;">
              <input type="checkbox" data-w="${key}" ${on ? 'checked' : ''}> ${esc(label)}
            </label>`).join('')}
      </div>`;

    const form = (k) => `
      <div data-gc-cp-form="${k.personId}" style="display:grid; grid-template-columns:repeat(auto-fit, minmax(120px, 1fr)); gap:4px; margin-top:6px;">
        ${!this._fmtAddress(k) ? `<div style="grid-column:1/-1; font-size:0.68rem; color:#f59e0b;">${esc(this._copy('no_address') || 'No address on file — type the pickup address.')}</div>` : ''}
        ${[['address1', k.address1], ['address2', k.address2], ['city', k.city], ['state', k.state], ['zip', k.zip]].map(([f, v]) =>
          `<input data-f="${f}" value="${esc(v || '')}" placeholder="${f[0].toUpperCase() + f.slice(1)}" style="font-size:0.72rem; padding:5px 6px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary); min-width:0;">`).join('')}
        ${willBoxes}
        <input data-f="note" placeholder="${esc(this._copy('note_ph') || 'Anything the driver should know')}" style="grid-column:1/-1; font-size:0.72rem; padding:5px 6px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary); min-width:0;">
        <button class="btn btn-primary" data-gc-cp="save" data-cp-person="${k.personId}" ${this.busy ? 'disabled' : ''} style="padding:4px 8px; font-size:0.7rem;">${esc(this._copy('save') || 'Post request')}</button>
      </div>`;

    // Personalized (owner: "why am i seeing ride request for everyone lol"):
    // a button only for yourself and your own kids. Staff keep the
    // post-on-behalf power, tucked into one dropdown instead of a wall of
    // buttons.
    const available = (cp.riders || []).filter(k => !k.open);
    const mine   = available.filter(k => k.mine !== false);   // older backend: treat all as mine
    const others = available.filter(k => k.mine === false);
    const askBtn = (k) => {
      const self = Number(k.personId) === me;
      const label = self
        ? (this._copy('request_mine') || '🚗 Request a ride')
        : (this._copy('request_kid', { name: k.name }) || `🚗 Request a ride for ${k.name}`);
      return `
        <div style="margin-top:6px;">
          <button class="btn btn-secondary" data-gc-cp="form" data-cp-person="${k.personId}" style="padding:3px 10px; font-size:0.7rem;">
            ${this.formFor === Number(k.personId) ? '✕ ' : ''}${esc(label)}
          </button>
          ${this.formFor === Number(k.personId) ? form(k) : ''}
        </div>`;
    };
    const behalfPicked = others.find(k => this.formFor === Number(k.personId));
    const behalf = others.length ? `
      <div style="margin-top:8px;">
        <select data-gc-cp-behalf style="font-size:0.7rem; padding:4px 6px; border-radius:6px; border:1px solid var(--border-color); background:var(--bg-primary); color:var(--text-primary); max-width:100%;">
          <option value="">${esc(this._copy('staff_pick') || "Request on someone's behalf…")}</option>
          ${others.map(k => `<option value="${k.personId}" ${this.formFor === Number(k.personId) ? 'selected' : ''}>${esc(k.name)}</option>`).join('')}
        </select>
        ${behalfPicked ? form(behalfPicked) : ''}
      </div>` : '';
    const askBtns = mine.map(askBtn).join('') + behalf;

    // A host with folds (EventScreen.panelFoldHtml — owner 11/11: every
    // pill rolled up) draws the panel as one; #my keeps the plain box.
    // Mig 5252 (owner 12/05 "a simple system"): asking for a ride is the
    // one-tap 🙋 in each direction now; the old ride-request form is gone
    // from the panel and requests already posted still show until done.
    void askBtns;
    const body = `
        ${this._departuresHtml()}
        ${rows ? `<div style="margin-top:6px;">${rows}</div>` : ''}
`;
    // The fold says what's inside before it opens: cars and who needs a ride.
    const nCars = (cp.carpools || []).length, nNeeds = (cp.needs || []).length;
    const title = esc([this._copy('title') || '🚗 Carpool',
      nCars ? (this._copy('fold_cars', { n: nCars }) || `${nCars} car(s)`) : '',
      nNeeds ? (this._copy('fold_needs', { n: nNeeds }) || `${nNeeds} need a ride`) : ''].filter(Boolean).join(' · '));
    if (this.host && typeof this.host.fold === 'function') return this.host.fold('carpool', title, body);
    return `
      <div style="margin-top:10px; border:1px solid var(--border-color); border-radius:12px; padding:10px 12px;">
        <div style="font-size:0.72rem; font-weight:700; opacity:0.8; margin-bottom:4px;">${title}</div>
        ${body}
      </div>`;
  }

  // The staff behalf-of dropdown ([data-gc-cp-behalf]) — hosts route its
  // change event here; picking a name opens that person's request form.
  behalf(value) {
    this.formFor = value ? Number(value) : null;
    this.host.rerender();
  }

  async click(btn, rootEl) {
    const action = btn.dataset.gcCp;
    if (action === 'dep-add') {
      const dir = btn.dataset.dir === 'home' ? 'home' : 'there';
      if (this.depAddOpen === dir) { this.depAddOpen = null; this.draft = null; this.host.rerender(); return; }
      this._openCreate(dir);
      return;
    }
    if (action === 'stop-row-add' && this.draft) {
      this.draft.stops.push({ from: '' });
      this.host.rerender();
      return;
    }
    if (action === 'stop-row-remove' && this.draft) {
      this.draft.stops.splice(Number(btn.dataset.i), 1);
      this.host.rerender();
      this._suggest();
      return;
    }
    if (action === 'need-on' || action === 'need-off') {
      return this._post(`/api/carpool/${this.host.fhEventId()}/need`,
        { person_id: Number(btn.dataset.cpPerson), direction: btn.dataset.dir, on: action === 'need-on' });
    }
    if (action === 'dep-retime') {
      return this._post(`/api/carpool/departures/${btn.dataset.dep}/retime`, {});
    }
    if (action === 'dep-stop-open') { const id = Number(btn.dataset.dep); this.stopFor = this.stopFor === id ? null : id; this.host.rerender(); return; }
    if (action === 'dep-stop-save') {
      const form = rootEl.querySelector(`[data-gc-cp-dep-form="stop-${btn.dataset.dep}"]`);
      const val = (f) => { const el = form && form.querySelector(`[data-f="${f}"]`); return el ? el.value.trim() : ''; };
      const ok = await this._post(`/api/carpool/${this.host.fhEventId()}/departures`, { ...this._fromValue(form), time: val('time'), stop_of: Number(btn.dataset.dep) });
      if (ok) { this.stopFor = null; this.host.rerender(); }
      return;
    }
    if (action === 'dep-edit-open') { const id = Number(btn.dataset.dep); this.editCar = this.editCar === id ? null : id; this.host.rerender(); return; }
    if (action === 'dep-join') {
      return this._post(`/api/carpool/departures/${btn.dataset.dep}/join`, { person_id: Number(btn.dataset.cpPerson) });
    }
    if (action === 'dep-leave') {
      return this._post(`/api/carpool/departures/${btn.dataset.dep}/leave`, { person_id: Number(btn.dataset.cpPerson) });
    }
    if (action === 'dep-remove') {
      return this._post(`/api/carpool/departures/${btn.dataset.dep}/remove`, {});
    }
    if (action === 'dep-save' || action === 'dep-update') {
      const key = action === 'dep-save' ? 'new' : btn.dataset.dep;
      const form = rootEl.querySelector(`[data-gc-cp-dep-form="${key}"]`);
      const val = (f) => { const el = form && form.querySelector(`[data-f="${f}"]`); return el ? el.value.trim() : ''; };
      let body;
      if (action === 'dep-save') {
        const d = this.draft || { dir: 'there', stops: [] };
        // Home: the car leaves the field (the suggestion's place).  There:
        // the route's stops in order (mig 5253).  An untouched time =
        // worked out (auto); a typed one is the driver's.
        const route = d.dir === 'home' ? [] : (d.stops || []).map(st => this._stopValue(st)).filter(v => v.address);
        // ⭐ Save this place: custom stops ticked to keep, before the car.
        for (const st of (d.dir === 'home' ? [] : d.stops || [])) {
          if (st.from !== 'other' || !(st.saveMine || st.saveAll) || !(st.other || '').trim()) continue;
          try {
            await this.auth.fetch('/api/carpool/spots', { method: 'POST', headers: { 'Content-Type': 'application/json' },
              body: JSON.stringify({ name: (st.name || '').trim(), address: st.other.trim(), shared: !!st.saveAll }) });
          } catch (e) { /* the car still saves */ }
        }
        const from = d.dir === 'home'
          ? { place: (d.sug && d.sug.place) || '', address: (d.sug && d.sug.address) || '' }
          : (route[0] || { place: '', address: '' });
        body = { ...from, time: val('time'), seats: Number(val('seats')) || 0, direction: d.dir, auto: !d.timeTouched,
                 stops: route.slice(1) };
      } else {
        // Edit: send the time only when it changed — a typed time makes
        // the car's times the driver's own (mig 5252).
        const time = val('time');
        body = { seats: Number(val('seats')) || 0, ...(form && form.querySelector('[data-f="from"]') ? this._fromValue(form) : {}),
                 ...(form && time !== form.dataset.origTime ? { time } : {}) };
      }
      const ok = action === 'dep-save'
        ? await this._post(`/api/carpool/${this.host.fhEventId()}/departures`, body)
        : await this._post(`/api/carpool/departures/${btn.dataset.dep}/edit`, body);
      if (ok) { this.depAddOpen = null; this.draft = null; this.editCar = null; this.host.rerender(); }
      return;
    }
    if (action === 'form') {
      const pid = Number(btn.dataset.cpPerson);
      this.formFor = this.formFor === pid ? null : pid;
      this.host.rerender();
      return;
    }
    if (action === 'options') {
      const id = Number(btn.dataset.cpId);
      if (this.optionsFor === id) { this.optionsFor = null; this.host.rerender(); return; }
      this.optionsFor = id;
      this.options = null;
      this.host.rerender();
      try {
        const res = await this.auth.fetch(`/api/carpool/requests/${id}/options`);
        const data = await res.json().catch(() => ({}));
        this.options = res.ok && data.success ? data : { options: [], missing: 'error' };
      } catch (err) {
        this.options = { options: [], missing: 'error' };
      }
      this.host.rerender();
      return;
    }
    if (this.busy) return;
    this.busy = true;
    this.host.rerender();
    try {
      let res;
      if (action === 'save') {
        const pid = Number(btn.dataset.cpPerson);
        const form = rootEl.querySelector(`[data-gc-cp-form="${pid}"]`);
        const val = (f) => { const el = form && form.querySelector(`[data-f="${f}"]`); return el ? el.value.trim() : ''; };
        const will = (k) => { const el = form && form.querySelector(`[data-w="${k}"]`); return el ? el.checked : false; };
        res = await this.auth.fetch(`/api/carpool/${this.host.fhEventId()}/requests`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ person_id: pid, address1: val('address1'), address2: val('address2'),
                                 city: val('city'), state: val('state'), zip: val('zip'), note: val('note'),
                                 willing_rider_home: will('rider_home'), willing_driver_home: will('driver_home'),
                                 willing_spot: will('spot'), willing_midpoint: will('midpoint') }),
        });
        if (res.ok) this.formFor = null;
      } else if (action === 'accept-with') {
        const id = Number(btn.dataset.cpId);
        const payload = btn.dataset.kind
          ? { meet_kind: btn.dataset.kind, ...(btn.dataset.spot ? { meet_spot_id: Number(btn.dataset.spot) } : {}) }
          : {};
        res = await this.auth.fetch(`/api/carpool/requests/${id}/accept`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(payload),
        });
        if (res.ok) { this.optionsFor = null; this.options = null; }
      } else {
        res = await this.auth.fetch(`/api/carpool/requests/${Number(btn.dataset.cpId)}/${action}`, { method: 'POST' });
      }
      const data = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
      await this.load();
    } catch (err) {
      this.host.toast(`⚠ ${err.message}`);
    } finally {
      this.busy = false;
      this.host.rerender();
    }
  }
}
window.CarpoolPanel = CarpoolPanel;
