// NavigationStateMachine - single source of truth for navigation
class NavigationStateMachine {
  constructor(screenManager, auth) {
    this.screenManager = screenManager;
    this.auth = auth;
    this.currentState = null;
    this.currentParams = {};

    // In-app back stack — one { screen, params } per browser history entry
    // behind the current one.  It mirrors window.history exactly: every
    // goTo() pushes here AND in the browser (even the same screen again
    // with new params — the browser gets an entry either way), and every
    // browser entry carries a copy of the stack behind it, so a reload or
    // the browser's own back/forward buttons (which wipe or bypass this
    // array) can never leave the two out of step.
    //
    // Why (2026-09-25): the owner reloaded on #attendance, pressed the
    // browser's back button (the pre-reload #attendance entry came back,
    // this array stayed empty), then the in-app ← — and the "no history"
    // fallback was the LOGIN screen.  It read as "it logged me out" though
    // the token was never touched.  Now the stack survives all of that,
    // and an empty stack goes home (role selection), never to login while
    // a session exists.
    this.history = [];

    // goBack() in flight: the entry we popped, until the browser's popstate
    // renders it (or the fallback timer does when no popstate comes).
    this._pendingBack = null;
    this._pendingBackTimer = null;

    // Back lands where you were (owner 12/03: "the back button in browser
    // should take you right back to where you were"): every goTo() first
    // writes the page being left — its scroll and, when it has one, its
    // resumeState() view (filters, pill, open folds) — onto its own history
    // entry, and walking back puts both back.  The browser's own scroll
    // restore is off: it fires before the rebuilt screen has loaded, so it
    // always landed at the top.
    this._scrollRestore = null;
    try { if ('scrollRestoration' in window.history) window.history.scrollRestoration = 'manual'; } catch (_) {}

    // Global context - persists across navigation
    this.context = {
      user: null,   // Set on login
      role: null,   // Set on role selection
      team: null    // Set on team selection
    };

    // Note the current screen whenever the app goes to the background
    // (see rememberForReturn).  pagehide covers browsers that skip
    // visibilitychange on the way out.
    document.addEventListener('visibilitychange', () => {
      if (document.visibilityState === 'hidden') this.rememberForReturn();
    });
    window.addEventListener('pagehide', () => this.rememberForReturn());

    // Listen for browser back/forward buttons (and our own goBack()).
    window.addEventListener('popstate', (event) => {
      const pending = this._pendingBack;
      this._clearPendingBack();
      this._inPopstate = true;
      try {
        if (event.state && event.state.screen) {
          this.handleBrowserNavigation(event.state);
        } else if (pending) {
          // The entry behind us carried no state (a hash set by hand, the
          // very first page load) — render what the in-app stack said was
          // there instead of leaving the screen untouched.
          this._showEntry(pending);
        }
      } finally {
        this._inPopstate = false;
      }
    });
  }

  // Update the context header display
  updateContextHeader() {
    const header = document.getElementById('context-header');
    const userEl = document.getElementById('context-user');
    const roleEl = document.getElementById('context-role');
    const teamEl = document.getElementById('context-team');

    // Show header if we have any context
    const hasContext = this.context.user || this.context.role || this.context.team;
    // PlayerViewer: no "User · Team" line (lib/viewer.js, owner 11/18).
    const shows = !!(window.Viewer && Viewer.account().showsContextLine);
    header.style.display = hasContext && shows ? 'block' : 'none';

    // Update each field
    userEl.textContent = this.context.user?.email || '';
    // No "Role" (owner 11/18: "role makes no sense … we enhance pages
    // depending on role but user never changes role").
    roleEl.textContent = '';
    roleEl.style.display = 'none';
    teamEl.style.display = this.context.team?.name ? '' : 'none';
    teamEl.textContent = this.context.team?.name || '';
  }

  // The stack as it is stored on a browser history entry: plain
  // { screen, params } pairs (params were already structured-cloned into
  // their own entry, so they clone here too), capped so a long session
  // cannot grow each entry without bound.
  _stackSnapshot() {
    const keep = 40;
    const from = Math.max(0, this.history.length - keep);
    return this.history.slice(from).map((e) => ({ screen: e.screen, params: e.params || {}, scrollY: e.scrollY || 0 }));
  }

  _historyState(state, params, scrollY) {
    const out = {
      screen: state,
      context: { ...this.context },
      params: params,
      stack: this._stackSnapshot(),
    };
    if (scrollY) out.scrollY = scrollY;
    return out;
  }

  // The page being left, as it is right now: its params with the screen's
  // resumeState() view folded in as params.resume (the same hand-over a
  // phone reload uses — rememberForReturn), and the window's scroll.
  // Written onto the current browser entry, so Back returns to exactly this.
  _snapshotOutgoing() {
    const params = Object.assign({}, this.currentParams || {});
    const scrollY = Math.round(window.scrollY || window.pageYOffset || 0);
    try {
      const screen = this.screenManager.screens[this.currentState];
      const view = screen && screen.isMounted && typeof screen.resumeState === 'function' ? screen.resumeState() : null;
      if (view) params.resume = view;
    } catch (e) { /* a view that won't read: scroll alone */ }
    try {
      window.history.replaceState(this._historyState(this.currentState, params, scrollY), '', window.location.hash || this._hashFor(this.currentState, params));
    } catch (e) {
      // A view that won't clone: keep the entry as it was, scroll only.
      try { window.history.replaceState(this._historyState(this.currentState, this.currentParams || {}, scrollY), '', window.location.hash); } catch (_) {}
      return { params: this.currentParams || {}, scrollY };
    }
    return { params, scrollY };
  }

  // Put the window back at y once the rebuilt screen is tall enough —
  // screens fill in from fetches, so keep setting it as the page grows
  // (up to ~10 s), and stop the moment the reader scrolls, taps or types,
  // or goes somewhere else.
  _restoreScrollTo(y) {
    this._cancelScrollRestore();
    if (!y || y < 2) { window.scrollTo(0, 0); return; }
    const job = { y, timer: null, stop: null };
    const stopEvents = ['wheel', 'touchstart', 'keydown', 'mousedown'];
    job.stop = () => {
      if (job.timer) clearTimeout(job.timer);
      stopEvents.forEach((ev) => window.removeEventListener(ev, job.stop, true));
      if (this._scrollRestore === job) this._scrollRestore = null;
    };
    stopEvents.forEach((ev) => window.addEventListener(ev, job.stop, { capture: true, passive: true }));
    this._scrollRestore = job;
    let tries = 40;
    const put = () => {
      if (this._scrollRestore !== job) return;
      window.scrollTo(0, y);
      if (Math.abs((window.scrollY || 0) - y) <= 2 || --tries <= 0) { job.stop(); return; }
      job.timer = setTimeout(put, 250);
    };
    requestAnimationFrame(put);
  }

  _cancelScrollRestore() {
    if (this._scrollRestore) this._scrollRestore.stop();
  }

  // For screens that place the scroll themselves on entry (the Calendar's
  // jump to the NOW line): true while Back is putting it where it was.
  restoringScroll() {
    return !!this._scrollRestore;
  }

  _hashFor(state, params) {
    // When a screen has a sub-view concept (e.g. game-model-admin's
    // `entity`), fold it into the hash so the visible URL actually
    // reflects what's on screen instead of always reading the same bare
    // `#state` for every sub-view.
    // An opened event is #event/<id>/<pill> whichever screen draws it
    // (lib/event-kind-switch.js).
    if (params && params.event && window.EventKindSwitch && EventKindSwitch.SCREENS.includes(state)) {
      const h = EventKindSwitch.hash(params.event, params.pill || params.postType);
      if (h) return h;
    }
    // The one 📅 Calendar (owner 11/16) reads #calendar; its screen key is
    // still 'event-center'.
    if (state === 'event-center') return '#calendar';
    // The pyramid (owner 12/01) reads #pyramid/<league> — one stop for every
    // pyramid; its screen key is still 'apsl-pyramid' (old #apsl-pyramid links land).
    if (state === 'apsl-pyramid') return params && params.entity ? `#pyramid/${params.entity}` : '#pyramid';
    return params && params.entity ? `#${state}/${params.entity}` : `#${state}`;
  }

  goTo(state, params = {}) {
    // #role-selection was renamed #main-menu (2026-11-11); a saved return
    // point or an old link still lands.
    if (state === 'role-selection') state = 'main-menu';
    // Retired screens (2026-11-11, owner: "old code gunking this all up"):
    // the pre-calendar practice screens + the unlinked team dashboard.
    // Events live in Event Center now; an old link still lands somewhere.
    // An old #my door (sign-in link, RSVP text) opens Event Center on 👤 Mine,
    // staff included (mig 1296).
    if (state === 'my') params = { ...params, view: 'mine' };
    // #rsvps (RSVP Reminders) is the Calendar's 👥 By person since 11/16;
    // its filters (dashboard: kind, section; a saved return) ride along.
    if (state === 'rsvps') params = { mode: 'people', board: params.resume ? { resume: params.resume } : params };
    if (NavigationStateMachine.RETIRED[state]) state = NavigationStateMachine.RETIRED[state];
    // ⏳ The screen's loading shows like a boot log (components/boot-log.js, mig 1300).
    if (window.BootLog) BootLog.begin(state);
    // Store current state in history — every time, same screen or not,
    // because the browser gets an entry every time (see constructor).
    this._cancelScrollRestore();
    if (this.currentState) {
      // Inside a popstate the browser already sits on the entry walked to —
      // writing the page being left onto it would overwrite that entry.
      const left = this._inPopstate ? { params: this.currentParams || {}, scrollY: 0 } : this._snapshotOutgoing();
      this.history.push({ screen: this.currentState, params: left.params, scrollY: left.scrollY });
      if (this.history.length > 200) this.history.shift();
    }

    // Update context with any params
    if (params.team) {
      this.context.team = params.team;
    }
    if (params.user) {
      this.context.user = params.user;
    }
    if (params.role) {
      this.context.role = params.role;
    }

    // Update context header display
    this.updateContextHeader();

    // Update current state
    this.currentState = state;
    this.currentParams = params;

    // Push state to browser history.
    const hash = this._hashFor(state, params);
    try {
      window.history.pushState(this._historyState(state, params), '', hash);
    } catch (e) {
      // Params that cannot be structured-cloned (a DOM node, a function)
      // would otherwise throw here and never show the screen.  Keep the
      // entry, drop the params from it.
      console.warn('Navigation: params not storable in history, entry kept without them', e);
      window.history.pushState(this._historyState(state, {}), '', hash);
    }

    // Tell screen manager to show the screen
    if (window.SyncStatus) SyncStatus.begin(state);   // 🟢🟡🔴 sync line starts again (components/sync-status.js)
    this.screenManager.show(state, params);
    window.scrollTo(0, 0);   // a new page starts at its top (the browser no longer does it)

    console.log(`Navigation: ${state}`, { context: this.context, history: this.history });
  }

  // Where a signed-in user lands: everyone on the role picker. Admins
  // landed on #dashboard from 2026-10-09; owner 2026-10-22 reversed it
  // ("leave dashboard but don't default to that … default to
  // #role-selection") — #dashboard stayed one tap away as the first
  // "Run the week" tile until it was retired 2026-12-01.
  // Since 11/16 the menu groups are a bar on top of every page (owner:
  // "the main menu doesn't make sense anymore … i have to hit back all the
  // time"), so everyone lands on the 📅 Calendar; #main-menu is 👤 Account.
  home() {
    return 'event-center';
  }

  // Coming back to the app after a few minutes away.  Owner 2026-10-22:
  // texting a no-RSVP player from #rsvps "closes and moves me from that
  // area … i gotta go back in" — a REMIND / sms: / mailto: hand-off
  // sends the installed app to the background, the phone often reloads
  // it on the way back, and a cold start always landed on home().  So
  // every time the page is hidden it notes where it was; a start within
  // RESUME_MS puts the user back there.  Opening the app later still
  // lands on home().
  static RESUME_KEY = 'fhResume';
  static RESUME_MS  = 10 * 60 * 1000;

  rememberForReturn() {
    if (!this.currentState || ['login', 'oauth-success'].includes(this.currentState)) return;
    try {
      // A screen with in-memory view state (open groups, picked filters)
      // hands it over through resumeState(); it comes back to that
      // screen's onEnter as params.resume.
      const screen = this.screenManager.screens[this.currentState];
      const view = screen && typeof screen.resumeState === 'function' ? screen.resumeState() : null;
      const params = Object.assign({}, this.currentParams || {});
      if (view) params.resume = view; else delete params.resume;
      localStorage.setItem(NavigationStateMachine.RESUME_KEY, JSON.stringify({
        screen: this.currentState,
        params,
        role:   this.context.role,
        team:   this.context.team,
        at:     Date.now(),
      }));
    } catch (e) {
      // Params that won't serialise, or storage blocked: start() goes home.
    }
  }

  // The remembered screen when it is recent and still exists, else null.
  // Read once — a second reload in the window resumes from the newer note.
  takeReturn() {
    try {
      const saved = JSON.parse(localStorage.getItem(NavigationStateMachine.RESUME_KEY) || 'null');
      localStorage.removeItem(NavigationStateMachine.RESUME_KEY);
      if (!saved || !saved.screen || Date.now() - saved.at > NavigationStateMachine.RESUME_MS) return null;
      if (!this.screenManager.screens[saved.screen]) return null;
      return saved;
    } catch (e) {
      return null;
    }
  }

  // A deep link opened while signed out (a coach cover text, mig 1634):
  // remembered here, and the first sign-in within AFTER_LOGIN_MS lands
  // there instead of home().  Read once.
  static AFTER_LOGIN_KEY = 'fhAfterLogin';
  static AFTER_LOGIN_MS  = 30 * 60 * 1000;

  stashAfterLogin(screen, params = {}) {
    try {
      localStorage.setItem(NavigationStateMachine.AFTER_LOGIN_KEY, JSON.stringify({ screen, params, at: Date.now() }));
    } catch (e) { /* storage blocked: sign-in lands home */ }
  }

  // After a sign-in: the stashed deep link when fresh, else home().
  afterLogin() {
    let saved = null;
    try {
      saved = JSON.parse(localStorage.getItem(NavigationStateMachine.AFTER_LOGIN_KEY) || 'null');
      localStorage.removeItem(NavigationStateMachine.AFTER_LOGIN_KEY);
    } catch (e) { saved = null; }
    if (saved && saved.screen && Date.now() - saved.at <= NavigationStateMachine.AFTER_LOGIN_MS
        && this.screenManager.screens[saved.screen]) {
      this.goTo(saved.screen, saved.params || {});
      return;
    }
    this.goTo(this.home());
  }

  goBack() {
    if (this.history.length === 0) {
      // Nothing behind us in this session.  Home for a signed-in user;
      // login only when there is no session to go home to.
      const home = (this.auth && this.auth.isLoggedIn()) ? this.home() : 'login';
      console.log(`No history, going to ${home}`);
      if (home === 'login') this.context.user = null;
      this.goTo(home);
      return;
    }

    // Clear context based on current screen before going back
    this.clearContextForScreen(this.currentState);

    // Pop previous state from history
    const previous = this.history.pop();
    this.currentState = previous.screen;
    this.currentParams = previous.params || {};

    console.log(`Navigation: back to ${previous.screen}`, { context: this.context, history: this.history });

    // Update context header
    this.updateContextHeader();

    // Let the browser walk back one entry; its popstate renders that
    // entry with the context, params and stack saved on it — one render,
    // not the double load (context-as-params + popstate) this used to do.
    // If no popstate arrives (the browser has nothing behind us), render
    // the popped entry ourselves.
    this._pendingBack = previous;
    this._pendingBackTimer = setTimeout(() => {
      if (this._pendingBack !== previous) return;
      this._clearPendingBack();
      this._showEntry(previous);
    }, 300);
    window.history.back();
  }

  _clearPendingBack() {
    this._pendingBack = null;
    if (this._pendingBackTimer) {
      clearTimeout(this._pendingBackTimer);
      this._pendingBackTimer = null;
    }
  }

  // Render a popped stack entry when the browser could not (no entry
  // behind us, or one without state).  replaceState so the URL and the
  // entry's stored state match what is on screen.
  _showEntry(entry) {
    // A retired screen in the stack (#calendar, #rsvps … 11/16) goes
    // through goTo's redirects instead of a screen that is no longer there.
    if (NavigationStateMachine.RETIRED[entry.screen]) { this.goTo(entry.screen, entry.params || {}); return; }
    const params = entry.params || {};
    this.currentState = entry.screen;
    this.currentParams = params;
    try {
      window.history.replaceState(this._historyState(entry.screen, params), '', this._hashFor(entry.screen, params));
    } catch (_) { /* nothing to do — the screen still shows */ }
    if (window.SyncStatus) SyncStatus.begin(entry.screen);   // 🟢🟡🔴 sync line starts again (components/sync-status.js)
    this._restoreScrollTo(entry.scrollY || 0);   // set before show, so the screen sees restoringScroll()
    this.screenManager.show(entry.screen, params);
  }

  // Handle browser back/forward button navigation
  handleBrowserNavigation(state) {
    console.log('Browser navigation detected:', state);

    // A signed-in user never lands back on the login (or the OAuth
    // hand-off) screen by walking history — those entries predate the
    // session.  Home instead.
    if ((state.screen === 'login' || state.screen === 'oauth-success')
        && this.auth && this.auth.isLoggedIn()) {
      this.goTo(this.home());
      return;
    }

    // Restore context from history state
    if (state.context) {
      this.context = state.context;
    }
    if (NavigationStateMachine.RETIRED[state.screen]) { this.goTo(state.screen, state.params || {}); return; }

    // Update internal state — including the in-app back stack as it was
    // when this entry was created, so the ← button keeps working after
    // browser back/forward or a reload.
    this.currentState = state.screen;
    this.currentParams = state.params || {};
    this.history = Array.isArray(state.stack)
      ? state.stack.map((e) => ({ screen: e.screen, params: e.params || {}, scrollY: e.scrollY || 0 }))
      : [];

    // Update context header
    this.updateContextHeader();

    // Back / Forward within one screen (the pyramid's picks, owner 12/03): a screen with onSameScreen(params) changes in
    // place instead of being rebuilt.
    const cur = this.screenManager.currentScreen;
    this._restoreScrollTo(state.scrollY || 0);   // where you were on that page
    if (cur && cur === this.screenManager.screens[state.screen] && typeof cur.onSameScreen === 'function'
        && cur.onSameScreen(this.currentParams)) return;

    // Show the screen
    if (window.SyncStatus) SyncStatus.begin(state.screen);   // 🟢🟡🔴 sync line starts again (components/sync-status.js)
    this.screenManager.show(state.screen, this.currentParams);
  }

  // Clear context set by specific screens when navigating back
  clearContextForScreen(screenName) {
    switch(screenName) {
      // (#main-menu used to clear the user on Back — it was the top of the
      // app.  Since 11/16 it is 👤 Account, an ordinary page.)
    }
  }

  // Clear history (useful after logout)
  clearHistory() {
    this.history = [];
    this.currentState = null;
    this.currentParams = {};
    this._clearPendingBack();
    this._cancelScrollRestore();
  }
}

// Old screen names → where they land now (see goTo).
NavigationStateMachine.RETIRED = {
  // #pyramid is the pyramid's address (owner 12/01); its screen key is still
  // 'apsl-pyramid' — a goTo('pyramid') (a to-do's ➡ link) lands there, not nowhere.
  "pyramid": "apsl-pyramid",
  // #my lives inside Event Center now (its 👤 Mine section, owner 11/11):
  // sign-in links, RSVP texts, the RSVP tile and old bookmarks land there.
  "my": "event-center",
  // The old #calendar (calendar.js, the Google-mirror ops view) folded into
  // the one 📅 Calendar 2026-11-16 (owner: "rsvp, calendar and event center
  // should be one page").
  "calendar": "event-center",
  "rsvps": "event-center",
  "team-dashboard": "main-menu",
  // #dashboard (mig 548) retired 2026-12-01 (owner: "i don't even use the
  // dashbaord lol"); each tile's own page is in the menu.
  "dashboard": "event-center",
  // #payments was renamed #tuition (mig 1293, 2026-11-12).
  "payments": "tuition",
  // #cash-flow ("Money In & Out") retired 2026-11-14 (mig 1379): #finances is
  // the standard nonprofit reports only.
  "cash-flow": "finances",
  "practice-options": "event-center", "practice-management": "event-center",
  "practice-form": "event-center", "practice-list": "event-center", "practice-detail": "event-center",
};
